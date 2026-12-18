/*
 * board.c — BlackPill (STM32F411CEU6, Cortex-M4F) BSP.
 *
 * Clock tree (RM0383 Rev 4 §6.2, §6.3.2, §3.4.1, §5.4.1; DS10314 Rev 8):
 *   HSE 25 MHz / PLLM 25 = 1 MHz -> VCO = 1 MHz x 200 = 200 MHz -> PLLP /2 = 100 MHz
 *   AHB /1 -> HCLK 100 MHz; APB1 /2 -> PCLK1 50 MHz (max 50 MHz);
 *   APB2 /1 -> PCLK2 100 MHz
 *   PWR_CR.VOS = Scale 1 (0b11) for fHCLK <= 100 MHz
 *   Flash latency 3 WS (90 MHz < HCLK <= 100 MHz at 2.7-3.6 V)
 *   SysTick: HCLK 100 MHz / 1000 = 100000 cycles per 1 ms tick.
 * If the HSE or PLL does not start within the bounded wait, the board stays on
 * HSI 16 MHz (all buses 16 MHz) and still brings up SysTick.
 *
 * Pin/AF choices: see board_config.h and docs/design/clock-tree-blackpill.md.
 * Hardware status: UNTESTED-HW (no board was run in P0).
 */
#include <stddef.h>
#include <stdint.h>

#include "mdrv/board.h"
#include "mdrv/caps.h"
#include "board_config.h"
#include "core/crit.h"
#include "core/timeout.h"
#include "port/common/reg.h"
#include "port/common/rcc_periph.h"
#include "stm32f4xx.h"

/* Compile-time clock-tree constraints (RM0383 Rev 4 §6.3.2; DS10314 Rev 8). */
_Static_assert(BOARD_HSE_HZ >= 4000000UL && BOARD_HSE_HZ <= 26000000UL,
               "F411 HSE must be 4-26 MHz (DS10314 Table 37)");
_Static_assert(BOARD_PLL_M >= 2U && BOARD_PLL_M <= 63U, "PLLM range 2..63");
_Static_assert(BOARD_PLL_N >= 50U && BOARD_PLL_N <= 432U, "PLLN range 50..432");
_Static_assert((BOARD_HSE_HZ / BOARD_PLL_M) >= 1000000UL && (BOARD_HSE_HZ / BOARD_PLL_M) <= 2000000UL,
               "VCO input 1..2 MHz (RM0383 §6.3.2 PLLM)");
_Static_assert((BOARD_HSE_HZ / BOARD_PLL_M) * BOARD_PLL_N >= 100000000UL &&
                   (BOARD_HSE_HZ / BOARD_PLL_M) * BOARD_PLL_N <= 432000000UL,
               "VCO output 100..432 MHz (RM0383 §6.3.2 PLLN)");
_Static_assert((BOARD_PLL_P == 2U) || (BOARD_PLL_P == 4U) || (BOARD_PLL_P == 6U) ||
                   (BOARD_PLL_P == 8U),
               "PLLP must be 2, 4, 6 or 8");
_Static_assert(BOARD_SYSCLK_HZ == ((BOARD_HSE_HZ / BOARD_PLL_M) * BOARD_PLL_N) / BOARD_PLL_P,
               "SYSCLK = VCO / PLLP");
_Static_assert(BOARD_SYSCLK_HZ <= 100000000UL, "F411 max SYSCLK 100 MHz (RM0383 §6.2)");
_Static_assert(BOARD_HCLK_HZ == BOARD_SYSCLK_HZ, "BlackPill HPRE = /1");
_Static_assert(BOARD_PCLK1_HZ <= 50000000UL, "F411 APB1 max 50 MHz (RM0383 §6.2)");
_Static_assert(BOARD_PCLK2_HZ <= 100000000UL, "F411 APB2 max 100 MHz (RM0383 §6.2)");
_Static_assert(BOARD_FLASH_LATENCY == 3U && BOARD_SYSCLK_HZ > 90000000UL && BOARD_SYSCLK_HZ <= 100000000UL,
               "F411 flash latency 3 WS for 90 < HCLK <= 100 MHz (RM0383 §3.4.1 Table 5)");

#define BOARD_HSE_SPIN_LIMIT 400000UL
#define BOARD_PLL_SPIN_LIMIT 40000UL

extern uint32_t _estack;

/* CMSIS-Core symbol; BSP owns the clock tree (no vendor system file). */
uint32_t SystemCoreClock = BOARD_SYSCLK_HZ;

static volatile uint32_t g_tick_ms;
static uint32_t g_sysclk_hz = BOARD_SYSCLK_HZ;
static uint32_t g_hclk_hz = BOARD_HCLK_HZ;
static uint32_t g_pclk1_hz = BOARD_PCLK1_HZ;
static uint32_t g_pclk2_hz = BOARD_PCLK2_HZ;

static GPIO_TypeDef *const g_gpio_ports[5] = {GPIOA, GPIOB, GPIOC, GPIOD, GPIOE};

void SysTick_Handler(void);

/* ---------------- platform hooks (core/crit.h, core/timeout.h) ---------------- */

mdrv_crit_key_t mdrv_crit_lock(void) {
    uint32_t primask = __get_PRIMASK();
    __disable_irq();
    return primask;
}

void mdrv_crit_unlock(mdrv_crit_key_t key) {
    __set_PRIMASK(key);
}

uint32_t mdrv_tick_now_ms(void) {
    return g_tick_ms;
}

void SysTick_Handler(void) {
    g_tick_ms++;
}

/* ---------------- helpers ---------------- */

static bool spin_until_bits_set(const volatile uint32_t *reg, uint32_t mask, uint32_t limit) {
    for (uint32_t i = 0U; i < limit; i++) {
        if ((reg_read32(reg) & mask) == mask) {
            return true;
        }
    }
    return false;
}

/* Configure one F4 GPIO pin as alternate function (RM0383 §8.4; DS10314 Table 9).
 * open_drain selects OTYPER bit; pull selects PUPDR (0 none, 1 pull-up). */
static void f4_gpio_af(uint8_t port_idx, uint8_t pin, uint8_t af, bool open_drain, uint8_t pull) {
    if ((port_idx >= 5U) || (pin >= 16U)) {
        return;
    }
    GPIO_TypeDef *port = g_gpio_ports[port_idx];
    uint32_t shift2 = (uint32_t)pin * 2U;
    uint32_t shift4 = (uint32_t)(pin < 8U ? pin : (uint8_t)(pin - 8U)) * 4U;
    reg_rmw32(&port->MODER, 0x3UL << shift2, 0x2UL << shift2);
    reg_rmw32(&port->PUPDR, 0x3UL << shift2, (uint32_t)pull << shift2);
    reg_rmw32(&port->OTYPER, 1UL << pin, open_drain ? (1UL << pin) : 0UL);
    reg_rmw32(&port->OSPEEDR, 0x3UL << shift2, 0x2UL << shift2);
    /* CMSIS device headers expose the two AF registers as AFR[0]=AFRL, AFR[1]=AFRH. */
    if (pin < 8U) {
        reg_rmw32(&port->AFR[0], 0xFUL << shift4, (uint32_t)af << shift4);
    } else {
        reg_rmw32(&port->AFR[1], 0xFUL << shift4, (uint32_t)af << shift4);
    }
}

/* ---------------- clock tree ---------------- */

static void blackpill_clock_fallback(void) {
    /* HSI 16 MHz, all prescalers /1, 0 WS (RM0383 §3.4.1 reset state). */
    reg_rmw32(&RCC->CFGR, RCC_CFGR_SW_Msk, RCC_CFGR_SW_HSI);
    reg_rmw32(&RCC->CFGR, RCC_CFGR_HPRE_Msk | RCC_CFGR_PPRE1_Msk | RCC_CFGR_PPRE2_Msk,
              RCC_CFGR_HPRE_DIV1 | RCC_CFGR_PPRE2_DIV1);
    reg_rmw32(&FLASH->ACR, FLASH_ACR_LATENCY_Msk, 0U);
    g_sysclk_hz = 16000000UL;
    g_hclk_hz = 16000000UL;
    g_pclk1_hz = 16000000UL;
    g_pclk2_hz = 16000000UL;
    SystemCoreClock = g_sysclk_hz;
}

static bool blackpill_clock_init(void) {
    /* 1. Voltage scaling: enable PWR clock, select Scale 1, wait VOSRDY (RM0383 §5.4.1). */
    (void)rcc_periph_enable(RCC_PERIPH_SYSCFG);
    reg_set_bits32(&RCC->APB1ENR, RCC_APB1ENR_PWREN);
    reg_rmw32(&PWR->CR, PWR_CR_VOS_Msk, PWR_CR_VOS_0 | PWR_CR_VOS_1);
    if (!spin_until_bits_set(&PWR->CSR, PWR_CSR_VOSRDY, BOARD_HSE_SPIN_LIMIT)) {
        blackpill_clock_fallback();
        return false;
    }

    /* 2. Start HSE and wait HSERDY (RM0383 §6.3.1 RCC_CR). */
    reg_set_bits32(&RCC->CR, RCC_CR_HSEON);
    if (!spin_until_bits_set(&RCC->CR, RCC_CR_HSERDY, BOARD_HSE_SPIN_LIMIT)) {
        reg_clear_bits32(&RCC->CR, RCC_CR_HSEON);
        blackpill_clock_fallback();
        return false;
    }

    /* 3. Flash latency 3 WS + ART caches before raising SYSCLK (RM0383 §3.4.1). */
    reg_rmw32(&FLASH->ACR, FLASH_ACR_LATENCY_Msk, BOARD_FLASH_LATENCY << FLASH_ACR_LATENCY_Pos);
    reg_set_bits32(&FLASH->ACR, FLASH_ACR_PRFTEN | FLASH_ACR_ICEN | FLASH_ACR_DCEN);
    (void)reg_read32(&FLASH->ACR);

    /* 4. Configure PLL: PLLM, PLLN, PLLP=2 (00), PLLSRC=HSE, PLLQ (RM0383 §6.3.2 PLLCFGR). */
    uint32_t pllcfgr = ((uint32_t)BOARD_PLL_M << RCC_PLLCFGR_PLLM_Pos) |
                       ((uint32_t)BOARD_PLL_N << RCC_PLLCFGR_PLLN_Pos) |
                       ((uint32_t)(BOARD_PLL_P / 2U - 1U) << RCC_PLLCFGR_PLLP_Pos) |
                       RCC_PLLCFGR_PLLSRC_HSE |
                       ((uint32_t)BOARD_PLL_Q << RCC_PLLCFGR_PLLQ_Pos);
    reg_rmw32(&RCC->PLLCFGR,
              RCC_PLLCFGR_PLLM_Msk | RCC_PLLCFGR_PLLN_Msk | RCC_PLLCFGR_PLLP_Msk |
                  RCC_PLLCFGR_PLLSRC_Msk | RCC_PLLCFGR_PLLQ_Msk,
              pllcfgr);

    /* 5. Prescalers: HPRE=/1, PPRE1=/2, PPRE2=/1 (RM0383 §6.3.3 CFGR). */
    reg_rmw32(&RCC->CFGR, RCC_CFGR_HPRE_Msk | RCC_CFGR_PPRE1_Msk | RCC_CFGR_PPRE2_Msk,
              RCC_CFGR_HPRE_DIV1 | RCC_CFGR_PPRE1_DIV2 | RCC_CFGR_PPRE2_DIV1);

    /* 6. Enable PLL and wait PLLRDY. */
    reg_set_bits32(&RCC->CR, RCC_CR_PLLON);
    if (!spin_until_bits_set(&RCC->CR, RCC_CR_PLLRDY, BOARD_PLL_SPIN_LIMIT)) {
        reg_clear_bits32(&RCC->CR, RCC_CR_PLLON);
        blackpill_clock_fallback();
        return false;
    }

    /* 7. Switch SYSCLK to PLL and wait SWS == PLL. */
    reg_rmw32(&RCC->CFGR, RCC_CFGR_SW_Msk, RCC_CFGR_SW_PLL);
    if (!spin_until_bits_set(&RCC->CFGR, RCC_CFGR_SWS_Msk, BOARD_PLL_SPIN_LIMIT) ||
        ((reg_read32(&RCC->CFGR) & RCC_CFGR_SWS_Msk) != RCC_CFGR_SWS_PLL)) {
        blackpill_clock_fallback();
        return false;
    }

    g_sysclk_hz = BOARD_SYSCLK_HZ;
    g_hclk_hz = BOARD_HCLK_HZ;
    g_pclk1_hz = BOARD_PCLK1_HZ;
    g_pclk2_hz = BOARD_PCLK2_HZ;
    SystemCoreClock = g_sysclk_hz;
    return true;
}

static void systick_init(uint32_t hclk_hz) {
    uint32_t reload = (hclk_hz / 1000UL) - 1UL;
    SysTick->CTRL = 0UL;
    SysTick->LOAD = reload & SysTick_LOAD_RELOAD_Msk;
    SysTick->VAL = 0UL;
    SysTick->CTRL = SysTick_CTRL_CLKSOURCE_Msk | SysTick_CTRL_TICKINT_Msk | SysTick_CTRL_ENABLE_Msk;
}

/* ---------------- board contract ---------------- */

void board_early_init(void) {
    /* F4 has no supply-configuration step before RAM use; nothing to do. */
}

void board_init(void) {
    (void)blackpill_clock_init();

    NVIC_SetPriority(SysTick_IRQn, 15U);
    systick_init(g_hclk_hz);

    /* Status LED PC13: output push-pull, low speed (RM0383 §8.4 GPIOx_MODER). */
    (void)rcc_periph_enable(RCC_PERIPH_GPIOC);
    reg_rmw32(&GPIOC->MODER, 0x3UL << (13U * 2U), 0x1UL << (13U * 2U));
    reg_clear_bits32(&GPIOC->OTYPER, 1UL << 13U);
    reg_write32(&GPIOC->BSRR, GPIO_BSRR_BS13); /* LED off */
}

uint32_t board_clock_hz(board_clk_t clk) {
    switch (clk) {
    case BOARD_CLK_SYSCLK:
        return g_sysclk_hz;
    case BOARD_CLK_HCLK:
        return g_hclk_hz;
    case BOARD_CLK_PCLK1:
        return g_pclk1_hz;
    case BOARD_CLK_PCLK2:
        return g_pclk2_hz;
    case BOARD_CLK_PCLK3:
    case BOARD_CLK_PCLK4:
    case BOARD_CLK_COUNT:
    default:
        return 0UL; /* PCLK3/PCLK4 do not exist on F4 */
    }
}

uint32_t board_periph_clock_hz(mdrv_periph_t p, uint8_t instance) {
    switch (p) {
    case MDRV_PERIPH_UART:
        if ((instance == 1U) || (instance == 6U)) {
            return g_pclk2_hz; /* USART1/6 on APB2 */
        }
        if (instance == 2U) {
            return g_pclk1_hz; /* USART2 on APB1 */
        }
        return 0UL;
    case MDRV_PERIPH_SPI:
        if ((instance == 1U) || (instance == 4U) || (instance == 5U)) {
            return g_pclk2_hz; /* SPI1/4/5 on APB2 */
        }
        if ((instance == 2U) || (instance == 3U)) {
            return g_pclk1_hz; /* SPI2/3 on APB1 */
        }
        return 0UL;
    case MDRV_PERIPH_I2C:
        if ((instance >= 1U) && (instance <= 3U)) {
            return g_pclk1_hz; /* I2C1/2/3 on APB1 */
        }
        return 0UL;
    case MDRV_PERIPH_DMA:
        return (instance <= 1U) ? g_hclk_hz : 0UL;
    case MDRV_PERIPH_CAN:
        return 0UL; /* STM32F411 has no CAN controller */
    case MDRV_PERIPH_COUNT:
    default:
        return 0UL;
    }
}

uint32_t board_tick_ms(void) {
    return g_tick_ms;
}

void board_pinmux(mdrv_periph_t p, uint8_t instance) {
    /* AF numbers from DS10314 Rev 8 Table 9; only UFQFPN48-bonded pins are used.
     * USART6 PA11/PA12 and I2C2/I2C3/SPI4/SPI5 pins are not usable on the WeAct
     * UFQFPN48 board (USB / not bonded) and are intentionally not configured. */
    switch (p) {
    case MDRV_PERIPH_UART:
        (void)rcc_periph_enable(RCC_PERIPH_GPIOA);
        if (instance == 1U) { /* PA9 TX, PA10 RX, AF7 */
            f4_gpio_af(0U, 9U, 7U, false, 0U);
            f4_gpio_af(0U, 10U, 7U, false, 1U);
        } else if (instance == 2U) { /* PA2 TX, PA3 RX, AF7 */
            f4_gpio_af(0U, 2U, 7U, false, 0U);
            f4_gpio_af(0U, 3U, 7U, false, 1U);
        }
        break;
    case MDRV_PERIPH_SPI:
        (void)rcc_periph_enable(RCC_PERIPH_GPIOA);
        (void)rcc_periph_enable(RCC_PERIPH_GPIOB);
        if (instance == 1U) { /* PA5 SCK, PA6 MISO, PA7 MOSI, AF5 */
            f4_gpio_af(0U, 5U, 5U, false, 0U);
            f4_gpio_af(0U, 6U, 5U, false, 0U);
            f4_gpio_af(0U, 7U, 5U, false, 0U);
        } else if (instance == 2U) { /* PB13 SCK, PB14 MISO, PB15 MOSI, AF5 */
            f4_gpio_af(1U, 13U, 5U, false, 0U);
            f4_gpio_af(1U, 14U, 5U, false, 0U);
            f4_gpio_af(1U, 15U, 5U, false, 0U);
        } else if (instance == 3U) { /* PB3 SCK, PB4 MISO, PB5 MOSI, AF6 (JTAG pins released) */
            f4_gpio_af(1U, 3U, 6U, false, 0U);
            f4_gpio_af(1U, 4U, 6U, false, 0U);
            f4_gpio_af(1U, 5U, 6U, false, 0U);
        }
        break;
    case MDRV_PERIPH_I2C:
        (void)rcc_periph_enable(RCC_PERIPH_GPIOB);
        if (instance == 1U) { /* PB6 SCL, PB7 SDA, AF4 open-drain + external pull-ups */
            f4_gpio_af(1U, 6U, 4U, true, 1U);
            f4_gpio_af(1U, 7U, 4U, true, 1U);
        }
        break;
    case MDRV_PERIPH_DMA:
    case MDRV_PERIPH_CAN:
    case MDRV_PERIPH_COUNT:
    default:
        break;
    }
}

void board_led(board_led_t led, bool on) {
    if (led != BOARD_LED_STATUS) {
        return;
    }
    if (on) {
        reg_write32(&GPIOC->BSRR, GPIO_BSRR_BR13);
    } else {
        reg_write32(&GPIOC->BSRR, GPIO_BSRR_BS13);
    }
}

bool board_dma_addr_ok(const void *addr, size_t len) {
    if ((addr == NULL) || (len == 0U)) {
        return false;
    }
    uintptr_t start = (uintptr_t)addr;
    uintptr_t end = start + len;
    if (end < start) {
        return false;
    }
    return (start >= (uintptr_t)BOARD_DMA_RAM_BASE) && (end <= (uintptr_t)BOARD_DMA_RAM_END);
}

bool board_i2c_recover(uint8_t instance) {
    /* I2C1 PB6 (SCL) / PB7 (SDA) open-drain bit-bang; AF restored afterwards. */
    if (instance != 1U) {
        return false;
    }
    (void)rcc_periph_enable(RCC_PERIPH_GPIOB);
    reg_rmw32(&GPIOB->MODER, (0x3UL << (6U * 2U)) | (0x3UL << (7U * 2U)), 0x1UL << (6U * 2U) | 0x1UL << (7U * 2U));
    reg_set_bits32(&GPIOB->OTYPER, (1UL << 6U) | (1UL << 7U));
    reg_write32(&GPIOB->BSRR, GPIO_BSRR_BS6 | GPIO_BSRR_BS7);
    for (uint32_t i = 0U; i < 9U; i++) {
        reg_write32(&GPIOB->BSRR, GPIO_BSRR_BR6);
        for (volatile uint32_t d = 0U; d < 200U; d++) {
        }
        reg_write32(&GPIOB->BSRR, GPIO_BSRR_BS6);
        for (volatile uint32_t d = 0U; d < 200U; d++) {
        }
    }
    reg_write32(&GPIOB->BSRR, GPIO_BSRR_BR7);
    for (volatile uint32_t d = 0U; d < 200U; d++) {
    }
    reg_write32(&GPIOB->BSRR, GPIO_BSRR_BS6);
    for (volatile uint32_t d = 0U; d < 200U; d++) {
    }
    reg_write32(&GPIOB->BSRR, GPIO_BSRR_BS7);
    for (volatile uint32_t d = 0U; d < 200U; d++) {
    }
    bool released = (reg_read32(&GPIOB->IDR) & (1UL << 7U)) != 0U;
    f4_gpio_af(1U, 6U, 4U, true, 1U);
    f4_gpio_af(1U, 7U, 4U, true, 1U);
    return released;
}
