/*
 * board.c — BluePill (STM32F103C8T6, Cortex-M3) BSP.
 *
 * Clock tree (RM0008 Rev 21 §7.2, §7.3; DS5319 Rev 20):
 *   HSE 8 MHz -> PLL x9 -> SYSCLK 72 MHz -> AHB /1 (HCLK 72 MHz)
 *   APB1 /2 -> PCLK1 36 MHz (max 36 MHz, RM0008 §7.2)
 *   APB2 /1 -> PCLK2 72 MHz (max 72 MHz)
 *   Flash latency 2 WS (RM0008 §3.3.3, 48 MHz < SYSCLK <= 72 MHz)
 *   SysTick: HCLK 72 MHz / 1000 = 72000 cycles per 1 ms tick.
 * If the HSE does not start within the bounded wait, the board stays on
 * HSI 8 MHz (SYSCLK = HCLK = PCLK1 = PCLK2 = 8 MHz) and still brings up SysTick.
 *
 * Pin/AF choices: see board_config.h and docs/design/clock-tree-bluepill.md.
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
#include "stm32f1xx.h"

/* Compile-time clock-tree constraints (RM0008 Rev 21 §7.2, §7.3; DS5319 Table 27). */
_Static_assert(BOARD_HSE_HZ >= 4000000UL && BOARD_HSE_HZ <= 16000000UL,
               "BluePill HSE must be 4-16 MHz (DS5319 Table 22)");
_Static_assert(BOARD_PLL_MUL >= 2U && BOARD_PLL_MUL <= 16U,
               "F1 PLLMUL range is x2..x16 (RM0008 RCC_CFGR.PLLMUL)");
_Static_assert(BOARD_SYSCLK_HZ == (BOARD_HSE_HZ * BOARD_PLL_MUL), "SYSCLK = HSE * PLLMUL");
_Static_assert(BOARD_SYSCLK_HZ <= 72000000UL, "F1 SYSCLK max 72 MHz (RM0008 RCC_CFGR.PLLMUL)");
_Static_assert(BOARD_HCLK_HZ == BOARD_SYSCLK_HZ, "BluePill HPRE = /1");
_Static_assert(BOARD_PCLK1_HZ <= 36000000UL, "F1 APB1 max 36 MHz (RM0008 §7.2)");
_Static_assert(BOARD_PCLK2_HZ <= 72000000UL, "F1 APB2 max 72 MHz (RM0008 §7.2)");
_Static_assert(BOARD_FLASH_LATENCY == 2U && BOARD_SYSCLK_HZ > 48000000UL && BOARD_SYSCLK_HZ <= 72000000UL,
               "F1 flash latency 2 WS for 48 MHz < SYSCLK <= 72 MHz (RM0008 §3.3.3)");

/* Bounded spin limits for startup waits (no SysTick yet). At HSI 8 MHz each
 * iteration is a few cycles; 400000 iterations is well above tSU(HSE) = 2 ms typ. */
#define BOARD_HSE_SPIN_LIMIT 400000UL
#define BOARD_PLL_SPIN_LIMIT 40000UL

/* Defined by the linker script and startup.c. */
extern uint32_t _estack;

/* CMSIS-Core expects this symbol; the BSP owns the clock tree (no vendor system file). */
uint32_t SystemCoreClock = BOARD_SYSCLK_HZ;

static volatile uint32_t g_tick_ms;
static uint32_t g_sysclk_hz = BOARD_SYSCLK_HZ;
static uint32_t g_hclk_hz = BOARD_HCLK_HZ;
static uint32_t g_pclk1_hz = BOARD_PCLK1_HZ;
static uint32_t g_pclk2_hz = BOARD_PCLK2_HZ;

static GPIO_TypeDef *const g_gpio_ports[4] = {GPIOA, GPIOB, GPIOC, GPIOD};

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

static uint8_t f1_gpio_nibble(uint8_t mode_cfg) {
    return (uint8_t)(mode_cfg & 0x0FU);
}

/* Configure one F1 GPIO pin: CRL/CRH 4-bit nibble = CNF[1:0]:MODE[1:0] (RM0008 §9.2.1-§9.2.2). */
static void f1_gpio_config(uint8_t port_idx, uint8_t pin, uint8_t mode_cfg) {
    if ((port_idx >= 4U) || (pin >= 16U)) {
        return;
    }
    GPIO_TypeDef *port = g_gpio_ports[port_idx];
    uint32_t shift = (uint32_t)((pin < 8U ? pin : (uint8_t)(pin - 8U)) * 4U);
    uint32_t mask = 0xFUL << shift;
    uint32_t val = (uint32_t)f1_gpio_nibble(mode_cfg) << shift;
    if (pin < 8U) {
        reg_rmw32(&port->CRL, mask, val);
    } else {
        reg_rmw32(&port->CRH, mask, val);
    }
}

static bool spin_until_bits_set(const volatile uint32_t *reg, uint32_t mask, uint32_t limit) {
    for (uint32_t i = 0U; i < limit; i++) {
        if ((reg_read32(reg) & mask) == mask) {
            return true;
        }
    }
    return false;
}

/* ---------------- clock tree ---------------- */

static bool bluepill_clock_init(void) {
    /* 1. Start HSE (RM0008 §7.3.1 RCC_CR.HSEON / HSERDY). */
    reg_set_bits32(&RCC->CR, RCC_CR_HSEON);
    if (!spin_until_bits_set(&RCC->CR, RCC_CR_HSERDY, BOARD_HSE_SPIN_LIMIT)) {
        reg_clear_bits32(&RCC->CR, RCC_CR_HSEON);
        g_sysclk_hz = 8000000UL; /* HSI 8 MHz fallback (RM0008 §7.2.2) */
        g_hclk_hz = 8000000UL;
        g_pclk1_hz = 8000000UL;
        g_pclk2_hz = 8000000UL;
        SystemCoreClock = g_sysclk_hz;
        return false;
    }

    /* 2. Flash latency 2 WS + prefetch before raising SYSCLK (RM0008 §3.3.3). */
    reg_rmw32(&FLASH->ACR, FLASH_ACR_LATENCY_Msk, BOARD_FLASH_LATENCY << FLASH_ACR_LATENCY_Pos);
    reg_set_bits32(&FLASH->ACR, FLASH_ACR_PRFTBE);
    (void)reg_read32(&FLASH->ACR);

    /* 3. Prescalers: HPRE=/1, PPRE1=/2, PPRE2=/1; PLL: HSE x9 (RM0008 §7.3.2). */
    reg_rmw32(&RCC->CFGR,
              RCC_CFGR_HPRE_Msk | RCC_CFGR_PPRE1_Msk | RCC_CFGR_PPRE2_Msk |
                  RCC_CFGR_PLLSRC_Msk | RCC_CFGR_PLLXTPRE_Msk | RCC_CFGR_PLLMULL_Msk,
              RCC_CFGR_HPRE_DIV1 | RCC_CFGR_PPRE1_DIV2 | RCC_CFGR_PPRE2_DIV1 |
                  RCC_CFGR_PLLSRC | (uint32_t)BOARD_PLL_MUL << RCC_CFGR_PLLMULL_Pos);

    /* 4. Enable PLL and wait PLLRDY. */
    reg_set_bits32(&RCC->CR, RCC_CR_PLLON);
    if (!spin_until_bits_set(&RCC->CR, RCC_CR_PLLRDY, BOARD_PLL_SPIN_LIMIT)) {
        reg_clear_bits32(&RCC->CR, RCC_CR_PLLON);
        g_sysclk_hz = 8000000UL;
        g_hclk_hz = 8000000UL;
        g_pclk1_hz = 8000000UL;
        g_pclk2_hz = 8000000UL;
        SystemCoreClock = g_sysclk_hz;
        return false;
    }

    /* 5. Switch SYSCLK to PLL and wait SWS == PLL (RM0008 §7.3.2 SW/SWS). */
    reg_rmw32(&RCC->CFGR, RCC_CFGR_SW_Msk, RCC_CFGR_SW_PLL);
    if (!spin_until_bits_set(&RCC->CFGR, RCC_CFGR_SWS_Msk, BOARD_PLL_SPIN_LIMIT) ||
        ((reg_read32(&RCC->CFGR) & RCC_CFGR_SWS_Msk) != RCC_CFGR_SWS_PLL)) {
        /* Fall back to HSI and leave prescalers at /1. */
        reg_rmw32(&RCC->CFGR, RCC_CFGR_SW_Msk, RCC_CFGR_SW_HSI);
        reg_rmw32(&RCC->CFGR, RCC_CFGR_HPRE_Msk | RCC_CFGR_PPRE1_Msk | RCC_CFGR_PPRE2_Msk,
                  RCC_CFGR_HPRE_DIV1 | RCC_CFGR_PPRE2_DIV1);
        reg_rmw32(&FLASH->ACR, FLASH_ACR_LATENCY_Msk, 0U);
        g_sysclk_hz = 8000000UL;
        g_hclk_hz = 8000000UL;
        g_pclk1_hz = 8000000UL;
        g_pclk2_hz = 8000000UL;
        SystemCoreClock = g_sysclk_hz;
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
    /* 1 ms tick from the processor clock (RM0008 §7.2.6; PM0056 SysTick). */
    uint32_t reload = (hclk_hz / 1000UL) - 1UL;
    SysTick->CTRL = 0UL;
    SysTick->LOAD = reload & SysTick_LOAD_RELOAD_Msk;
    SysTick->VAL = 0UL;
    SysTick->CTRL = SysTick_CTRL_CLKSOURCE_Msk | SysTick_CTRL_TICKINT_Msk | SysTick_CTRL_ENABLE_Msk;
}

/* ---------------- board contract ---------------- */

void board_early_init(void) {
    /* F1 has no supply-configuration step; nothing to do before .data/.bss setup. */
}

void board_init(void) {
    (void)bluepill_clock_init();

    /* SysTick priority: lowest (15) so driver IRQs are not delayed by the tick. */
    NVIC_SetPriority(SysTick_IRQn, 15U);
    systick_init(g_hclk_hz);

    /* Status LED on PC13: output push-pull 2 MHz (MODE=10, CNF=00), active low. */
    (void)rcc_periph_enable(RCC_PERIPH_GPIOC);
    f1_gpio_config(BOARD_LED_GPIO_PORT, BOARD_LED_PIN, 0x2U);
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
        return 0UL; /* PCLK3/PCLK4 do not exist on F1 */
    }
}

uint32_t board_periph_clock_hz(mdrv_periph_t p, uint8_t instance) {
    switch (p) {
    case MDRV_PERIPH_UART:
        if (instance == 1U) {
            return g_pclk2_hz; /* USART1 on APB2 */
        }
        if ((instance == 2U) || (instance == 3U)) {
            return g_pclk1_hz; /* USART2/3 on APB1 */
        }
        return 0UL;
    case MDRV_PERIPH_SPI:
        if (instance == 1U) {
            return g_pclk2_hz; /* SPI1 on APB2 */
        }
        if (instance == 2U) {
            return g_pclk1_hz; /* SPI2 on APB1 */
        }
        return 0UL;
    case MDRV_PERIPH_I2C:
        if ((instance == 1U) || (instance == 2U)) {
            return g_pclk1_hz; /* I2C1/2 on APB1 */
        }
        return 0UL;
    case MDRV_PERIPH_DMA:
        return (instance <= 1U) ? g_hclk_hz : 0UL;
    case MDRV_PERIPH_CAN:
        return (instance == 1U) ? g_pclk1_hz : 0UL; /* bxCAN on APB1 */
    case MDRV_PERIPH_COUNT:
    default:
        return 0UL;
    }
}

uint32_t board_tick_ms(void) {
    return g_tick_ms;
}

void board_pinmux(mdrv_periph_t p, uint8_t instance) {
    /* F1 nibble: AF push-pull 50 MHz = 0xB, input floating = 0x4, AF open-drain 50 MHz = 0xF.
     * RM0008 §9.3 default mappings (no AFIO remap); DS5319 Table 5. */
    switch (p) {
    case MDRV_PERIPH_UART:
        (void)rcc_periph_enable(RCC_PERIPH_GPIOA);
        (void)rcc_periph_enable(RCC_PERIPH_GPIOB);
        if (instance == 1U) { /* PA9 TX, PA10 RX */
            f1_gpio_config(0U, 9U, 0xBU);
            f1_gpio_config(0U, 10U, 0x4U);
        } else if (instance == 2U) { /* PA2 TX, PA3 RX */
            f1_gpio_config(0U, 2U, 0xBU);
            f1_gpio_config(0U, 3U, 0x4U);
        } else if (instance == 3U) { /* PB10 TX, PB11 RX */
            f1_gpio_config(1U, 10U, 0xBU);
            f1_gpio_config(1U, 11U, 0x4U);
        }
        break;
    case MDRV_PERIPH_SPI:
        (void)rcc_periph_enable(RCC_PERIPH_GPIOA);
        (void)rcc_periph_enable(RCC_PERIPH_GPIOB);
        if (instance == 1U) { /* PA5 SCK, PA6 MISO, PA7 MOSI */
            f1_gpio_config(0U, 5U, 0xBU);
            f1_gpio_config(0U, 6U, 0x4U);
            f1_gpio_config(0U, 7U, 0xBU);
        } else if (instance == 2U) { /* PB13 SCK, PB14 MISO, PB15 MOSI */
            f1_gpio_config(1U, 13U, 0xBU);
            f1_gpio_config(1U, 14U, 0x4U);
            f1_gpio_config(1U, 15U, 0xBU);
        }
        break;
    case MDRV_PERIPH_I2C:
        (void)rcc_periph_enable(RCC_PERIPH_GPIOB);
        if (instance == 1U) { /* PB6 SCL, PB7 SDA (open-drain) */
            f1_gpio_config(1U, 6U, 0xFU);
            f1_gpio_config(1U, 7U, 0xFU);
        } else if (instance == 2U) { /* PB10 SCL, PB11 SDA (conflicts with USART3) */
            f1_gpio_config(1U, 10U, 0xFU);
            f1_gpio_config(1U, 11U, 0xFU);
        }
        break;
    case MDRV_PERIPH_CAN:
        if (instance == 1U) { /* PA11 RX, PA12 TX (shares pins with USB) */
            (void)rcc_periph_enable(RCC_PERIPH_GPIOA);
            f1_gpio_config(0U, 11U, 0x4U);
            f1_gpio_config(0U, 12U, 0xBU);
        }
        break;
    case MDRV_PERIPH_DMA:
    case MDRV_PERIPH_COUNT:
    default:
        break;
    }
}

void board_led(board_led_t led, bool on) {
    if (led != BOARD_LED_STATUS) {
        return;
    }
    /* PC13 is active low: lit = output low (BSRR.BR13), off = output high (BSRR.BS13). */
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
        return false; /* address wrap */
    }
    return (start >= (uintptr_t)BOARD_DMA_RAM_BASE) && (end <= (uintptr_t)BOARD_DMA_RAM_END);
}

bool board_i2c_recover(uint8_t instance) {
    /* I2C1 PB6 (SCL) / PB7 (SDA) bit-bang: open-drain outputs (MODE=11, CNF=01 -> 0x7). */
    if (instance != 1U) {
        return false;
    }
    (void)rcc_periph_enable(RCC_PERIPH_GPIOB);
    f1_gpio_config(1U, 6U, 0x7U);
    f1_gpio_config(1U, 7U, 0x7U);
    reg_write32(&GPIOB->BSRR, GPIO_BSRR_BS6 | GPIO_BSRR_BS7);
    for (uint32_t i = 0U; i < 9U; i++) {
        reg_write32(&GPIOB->BSRR, GPIO_BSRR_BR6);
        for (volatile uint32_t d = 0U; d < 200U; d++) {
        }
        reg_write32(&GPIOB->BSRR, GPIO_BSRR_BS6);
        for (volatile uint32_t d = 0U; d < 200U; d++) {
        }
    }
    /* STOP: SDA low -> SCL high -> SDA high. */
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
    /* Restore alternate-function open-drain (RM0008 §9.1.9). */
    f1_gpio_config(1U, 6U, 0xFU);
    f1_gpio_config(1U, 7U, 0xFU);
    return released;
}
