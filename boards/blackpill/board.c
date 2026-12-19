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
 * If HSE, PLL, VOSRDY, or clock-switch confirmation fails within the bounded wait,
 * the BSP falls back to HSI 16 MHz (all buses 16 MHz) once HSIRDY and SWS == HSI
 * confirm, or leaves clocks at 0 Hz with SysTick disabled on unconfirmed fallback.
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
#include "core/irq_bindings.h"
#include "core/timeout.h"
#include "port/common/reg.h"
#include "port/common/rcc_periph.h"
#include "stm32f4xx.h"

/* Compile-time clock-tree constraints (RM0383 Rev 4 §6.3.2; DS10314 Rev 8). */
_Static_assert(BOARD_HSE_HZ >= 4000000UL && BOARD_HSE_HZ <= 26000000UL,
               "F411 HSE must be 4-26 MHz (DS10314 Table 37)");
_Static_assert(BOARD_PLL_M >= 2U && BOARD_PLL_M <= 63U, "PLLM range 2..63");
_Static_assert(BOARD_PLL_N >= 50U && BOARD_PLL_N <= 432U, "PLLN range 50..432");
_Static_assert((BOARD_HSE_HZ / BOARD_PLL_M) >= 1000000UL &&
                   (BOARD_HSE_HZ / BOARD_PLL_M) <= 2000000UL,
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
_Static_assert(BOARD_FLASH_LATENCY == 3U && BOARD_SYSCLK_HZ > 90000000UL &&
                   BOARD_SYSCLK_HZ <= 100000000UL,
               "F411 flash latency 3 WS for 90 < HCLK <= 100 MHz (RM0383 §3.4.1 Table 5)");
_Static_assert((BOARD_VOS_SCALE1 == 1U) && ((PWR_CR_VOS_0 | PWR_CR_VOS_1) == PWR_CR_VOS_Msk),
               "PWR_CR.VOS Scale 1 must be 0b11 (RM0383 §5.4.1)");

#define BOARD_HSE_SPIN_LIMIT 400000UL
#define BOARD_PLL_SPIN_LIMIT 40000UL

enum { CLK_HCLK = 0, CLK_PCLK1 = 1, CLK_PCLK2 = 2 };

typedef struct {
    uint8_t periph;
    uint8_t instance;
    uint8_t clk;
} board_clk_entry_t;

typedef struct {
    uint8_t periph;
    uint8_t instance;
    uint8_t port; /* 0=A .. 4=E */
    uint8_t pin;
    uint8_t af;
    uint8_t open_drain;
    uint8_t pull; /* 0 none, 1 pull-up */
} board_pin_entry_t;

/* Peripheral -> bus clock (RM0383 §6.2, Table 3: APB2 = USART1/6, SPI1/4/5;
 * APB1 = USART2, SPI2/3, I2C1-3; AHB1 = DMA1/2). No CAN on F411. */
static const board_clk_entry_t k_clk_table[] = {
    {MDRV_PERIPH_UART, 1U, CLK_PCLK2},
    {MDRV_PERIPH_UART, 6U, CLK_PCLK2},
    {MDRV_PERIPH_UART, 2U, CLK_PCLK1},
    {MDRV_PERIPH_SPI, 1U, CLK_PCLK2},
    {MDRV_PERIPH_SPI, 4U, CLK_PCLK2},
    {MDRV_PERIPH_SPI, 5U, CLK_PCLK2},
    {MDRV_PERIPH_SPI, 2U, CLK_PCLK1},
    {MDRV_PERIPH_SPI, 3U, CLK_PCLK1},
    {MDRV_PERIPH_I2C, 1U, CLK_PCLK1},
    {MDRV_PERIPH_I2C, 2U, CLK_PCLK1},
    {MDRV_PERIPH_I2C, 3U, CLK_PCLK1},
    {MDRV_PERIPH_DMA, 1U, CLK_HCLK},
    {MDRV_PERIPH_DMA, 2U, CLK_HCLK},
};

/* UFQFPN48-bonded pins only (DS10314 Table 9). AF: USART 7, SPI1/2 5, SPI3 6,
 * I2C1 4. USART6 (PA11/PA12 USB) and I2C2/I2C3/SPI4/SPI5 have no usable pins. */
static const board_pin_entry_t k_pin_table[] = {
    /* USART1 PA9 TX, PA10 RX (AF7) */
    {MDRV_PERIPH_UART, 1U, 0U, 9U, 7U, 0U, 0U},
    {MDRV_PERIPH_UART, 1U, 0U, 10U, 7U, 0U, 1U},
    /* USART2 PA2 TX, PA3 RX (AF7) */
    {MDRV_PERIPH_UART, 2U, 0U, 2U, 7U, 0U, 0U},
    {MDRV_PERIPH_UART, 2U, 0U, 3U, 7U, 0U, 1U},
    /* SPI1 PA5 SCK, PA6 MISO, PA7 MOSI (AF5) */
    {MDRV_PERIPH_SPI, 1U, 0U, 5U, 5U, 0U, 0U},
    {MDRV_PERIPH_SPI, 1U, 0U, 6U, 5U, 0U, 0U},
    {MDRV_PERIPH_SPI, 1U, 0U, 7U, 5U, 0U, 0U},
    /* SPI2 PB13 SCK, PB14 MISO, PB15 MOSI (AF5) */
    {MDRV_PERIPH_SPI, 2U, 1U, 13U, 5U, 0U, 0U},
    {MDRV_PERIPH_SPI, 2U, 1U, 14U, 5U, 0U, 0U},
    {MDRV_PERIPH_SPI, 2U, 1U, 15U, 5U, 0U, 0U},
    /* SPI3 PB3 SCK, PB4 MISO, PB5 MOSI (AF6; JTAG pins released by AF mode) */
    {MDRV_PERIPH_SPI, 3U, 1U, 3U, 6U, 0U, 0U},
    {MDRV_PERIPH_SPI, 3U, 1U, 4U, 6U, 0U, 0U},
    {MDRV_PERIPH_SPI, 3U, 1U, 5U, 6U, 0U, 0U},
    /* I2C1 PB6 SCL, PB7 SDA (AF4 open-drain + external pull-ups) */
    {MDRV_PERIPH_I2C, 1U, 1U, 6U, 4U, 1U, 1U},
    {MDRV_PERIPH_I2C, 1U, 1U, 7U, 4U, 1U, 1U},
};

#define BOARD_CLK_TABLE_LEN (sizeof(k_clk_table) / sizeof(k_clk_table[0]))
#define BOARD_PIN_TABLE_LEN (sizeof(k_pin_table) / sizeof(k_pin_table[0]))

extern uint32_t _estack;

/* CMSIS-Core symbol; BSP owns the clock tree (no vendor system file). */
uint32_t SystemCoreClock = BOARD_SYSCLK_HZ;

static volatile uint32_t g_tick_ms;
static uint32_t g_clk_hz[3] = {BOARD_HCLK_HZ, BOARD_PCLK1_HZ, BOARD_PCLK2_HZ};

static GPIO_TypeDef *const g_gpio_ports[5] = {GPIOA, GPIOB, GPIOC, GPIOD, GPIOE};

void SysTick_Handler(void);

/* Optional weak reference to the A2 DMA deferred-completion tick hook
 * (ADR-0015 item 11): resolves to the strong definition when linked and is
 * NULL (skipped) until A2 implements it. Never referenced when DMA is off. */
#if defined(MDRV_ENABLE_DMA) && MDRV_ENABLE_DMA && (defined(__GNUC__) || defined(__clang__))
void mdrv_dma_deferred_tick(void) MDRV_WEAK;
#endif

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
#if defined(MDRV_ENABLE_DMA) && MDRV_ENABLE_DMA && (defined(__GNUC__) || defined(__clang__))
    if (mdrv_dma_deferred_tick != NULL) {
        mdrv_dma_deferred_tick();
    }
#endif
}

/* ---------------- helpers ---------------- */

static bool spin_until_masked_eq(const volatile uint32_t *reg, uint32_t mask, uint32_t expected,
                                 uint32_t limit) {
    for (uint32_t i = 0U; i < limit; i++) {
        if ((reg_read32(reg) & mask) == expected) {
            return true;
        }
    }
    return false;
}

/* Configure one F4 GPIO pin as alternate function (RM0383 §8.4; DS10314 Table 9).
 * CMSIS device headers expose the two AF registers as AFR[0]=AFRL, AFR[1]=AFRH. */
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
    uint32_t afr_idx = (pin < 8U) ? 0U : 1U;
    reg_rmw32(&port->AFR[afr_idx], 0xFUL << shift4, (uint32_t)af << shift4);
}

/* ---------------- clock tree ---------------- */

static void blackpill_clock_set(uint32_t hz) {
    g_clk_hz[CLK_HCLK] = hz;
    g_clk_hz[CLK_PCLK1] = hz;
    g_clk_hz[CLK_PCLK2] = hz;
    SystemCoreClock = hz;
}

static bool blackpill_clock_fallback(void) {
    /* Confirm HSI ready and SWS == HSI BEFORE changing prescalers or lowering
     * flash latency (RM0383 §6.3.1, §6.3.3, §3.4.1). */
    reg_set_bits32(&RCC->CR, RCC_CR_HSION);
    if (!spin_until_masked_eq(&RCC->CR, RCC_CR_HSIRDY, RCC_CR_HSIRDY, BOARD_HSE_SPIN_LIMIT)) {
        blackpill_clock_set(0UL);
        return false;
    }
    reg_rmw32(&RCC->CFGR, RCC_CFGR_SW_Msk, RCC_CFGR_SW_HSI);
    if (!spin_until_masked_eq(&RCC->CFGR, RCC_CFGR_SWS_Msk, RCC_CFGR_SWS_HSI,
                              BOARD_PLL_SPIN_LIMIT)) {
        blackpill_clock_set(0UL);
        return false;
    }
    reg_rmw32(&RCC->CFGR, RCC_CFGR_HPRE_Msk | RCC_CFGR_PPRE1_Msk | RCC_CFGR_PPRE2_Msk,
              RCC_CFGR_HPRE_DIV1 | RCC_CFGR_PPRE1_DIV1 | RCC_CFGR_PPRE2_DIV1);
    reg_rmw32(&FLASH->ACR, FLASH_ACR_LATENCY_Msk, 0U);
    (void)reg_read32(&FLASH->ACR);
    reg_clear_bits32(&RCC->CR, RCC_CR_PLLON | RCC_CR_HSEON);
    if (!spin_until_masked_eq(&RCC->CR, RCC_CR_PLLRDY, 0U, BOARD_PLL_SPIN_LIMIT)) {
        blackpill_clock_set(0UL);
        return false;
    }
    blackpill_clock_set(16000000UL);
    return true;
}

static bool blackpill_vos_hse_start(void) {
    /* PLL must be disabled before changing PWR_CR.VOS (RM0383 §5.4.1). */
    if ((reg_read32(&RCC->CR) & (RCC_CR_PLLON | RCC_CR_PLLRDY)) != 0U) {
        return false;
    }
    /* Enable SYSCFG and PWR clocks; read back APB1ENR so PWR writes take effect (RM0383 §6.3.11). */
    (void)rcc_periph_enable(RCC_PERIPH_SYSCFG);
    reg_set_bits32(&RCC->APB1ENR, RCC_APB1ENR_PWREN);
    if ((reg_read32(&RCC->APB1ENR) & RCC_APB1ENR_PWREN) == 0U) {
        return false;
    }
    /* Write Scale 1 (0b11) while PLL is off; PWR_CSR.VOSRDY asserts only once PLLON is set (RM0383 §5.4.1-§5.4.2). */
    reg_rmw32(&PWR->CR, PWR_CR_VOS_Msk, PWR_CR_VOS_0 | PWR_CR_VOS_1);
    (void)reg_read32(&PWR->CR);

    /* Start HSE and wait HSERDY (RM0383 §6.3.1 RCC_CR). */
    reg_set_bits32(&RCC->CR, RCC_CR_HSEON);
    if (spin_until_masked_eq(&RCC->CR, RCC_CR_HSERDY, RCC_CR_HSERDY, BOARD_HSE_SPIN_LIMIT)) {
        return true;
    }
    reg_clear_bits32(&RCC->CR, RCC_CR_HSEON);
    return false;
}

static bool blackpill_pll_start(void) {
    /* PLL must remain disabled while programming PLLCFGR (RM0383 §6.3.2). */
    if ((reg_read32(&RCC->CR) & (RCC_CR_PLLON | RCC_CR_PLLRDY)) != 0U) {
        return false;
    }
    /* PLL: PLLM, PLLN, PLLP=2 (00), PLLSRC=HSE, PLLQ (RM0383 §6.3.2 PLLCFGR). */
    uint32_t pllcfgr = ((uint32_t)BOARD_PLL_M << RCC_PLLCFGR_PLLM_Pos) |
                       ((uint32_t)BOARD_PLL_N << RCC_PLLCFGR_PLLN_Pos) |
                       ((uint32_t)(BOARD_PLL_P / 2U - 1U) << RCC_PLLCFGR_PLLP_Pos) |
                       RCC_PLLCFGR_PLLSRC_HSE | ((uint32_t)BOARD_PLL_Q << RCC_PLLCFGR_PLLQ_Pos);
    reg_rmw32(&RCC->PLLCFGR,
              RCC_PLLCFGR_PLLM_Msk | RCC_PLLCFGR_PLLN_Msk | RCC_PLLCFGR_PLLP_Msk |
                  RCC_PLLCFGR_PLLSRC_Msk | RCC_PLLCFGR_PLLQ_Msk,
              pllcfgr);
    reg_set_bits32(&RCC->CR, RCC_CR_PLLON);
    if (!spin_until_masked_eq(&RCC->CR, RCC_CR_PLLRDY, RCC_CR_PLLRDY, BOARD_PLL_SPIN_LIMIT)) {
        reg_clear_bits32(&RCC->CR, RCC_CR_PLLON);
        return false;
    }
    /* Confirm VOSRDY after PLLON before switching SYSCLK to 100 MHz (RM0383 §5.4.1-§5.4.2). */
    if (!spin_until_masked_eq(&PWR->CSR, PWR_CSR_VOSRDY, PWR_CSR_VOSRDY, BOARD_PLL_SPIN_LIMIT)) {
        reg_clear_bits32(&RCC->CR, RCC_CR_PLLON);
        return false;
    }
    /* Prescalers after PLLRDY/VOSRDY and before SW=PLL: HPRE=/1, PPRE1=/2, PPRE2=/1 (RM0383 §6.3.3). */
    reg_rmw32(&RCC->CFGR, RCC_CFGR_HPRE_Msk | RCC_CFGR_PPRE1_Msk | RCC_CFGR_PPRE2_Msk,
              RCC_CFGR_HPRE_DIV1 | RCC_CFGR_PPRE1_DIV2 | RCC_CFGR_PPRE2_DIV1);
    return true;
}

static bool blackpill_clock_init(void) {
    bool on_hsi = (reg_read32(&RCC->CFGR) & RCC_CFGR_SWS_Msk) == RCC_CFGR_SWS_HSI;
    bool pll_active = (reg_read32(&RCC->CR) & (RCC_CR_PLLON | RCC_CR_PLLRDY)) != 0U;
    if ((!on_hsi || pll_active) && !blackpill_clock_fallback()) {
        return false;
    }
    if ((reg_read32(&RCC->CR) & (RCC_CR_PLLON | RCC_CR_PLLRDY)) != 0U) {
        (void)blackpill_clock_fallback();
        return false;
    }
    if (!blackpill_vos_hse_start()) {
        (void)blackpill_clock_fallback();
        return false;
    }
    /* Flash latency 3 WS + ART caches before raising SYSCLK (RM0383 §3.4.1). */
    reg_rmw32(&FLASH->ACR, FLASH_ACR_LATENCY_Msk, BOARD_FLASH_LATENCY << FLASH_ACR_LATENCY_Pos);
    reg_set_bits32(&FLASH->ACR, FLASH_ACR_PRFTEN | FLASH_ACR_ICEN | FLASH_ACR_DCEN);
    (void)reg_read32(&FLASH->ACR);

    if (!blackpill_pll_start()) {
        (void)blackpill_clock_fallback();
        return false;
    }
    /* Switch SYSCLK to PLL and confirm SWS == PLL. */
    reg_rmw32(&RCC->CFGR, RCC_CFGR_SW_Msk, RCC_CFGR_SW_PLL);
    if (!spin_until_masked_eq(&RCC->CFGR, RCC_CFGR_SWS_Msk, RCC_CFGR_SWS_PLL,
                              BOARD_PLL_SPIN_LIMIT)) {
        (void)blackpill_clock_fallback();
        return false;
    }
    g_clk_hz[CLK_HCLK] = BOARD_HCLK_HZ;
    g_clk_hz[CLK_PCLK1] = BOARD_PCLK1_HZ;
    g_clk_hz[CLK_PCLK2] = BOARD_PCLK2_HZ;
    SystemCoreClock = BOARD_SYSCLK_HZ;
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
    if (g_clk_hz[CLK_HCLK] >= 1000UL) {
        systick_init(g_clk_hz[CLK_HCLK]);
    } else {
        SysTick->CTRL = 0UL;
    }

    /* Status LED PC13: output push-pull, low speed (RM0383 §8.4 GPIOx_MODER). */
    (void)rcc_periph_enable(RCC_PERIPH_GPIOC);
    reg_rmw32(&GPIOC->MODER, 0x3UL << (13U * 2U), 0x1UL << (13U * 2U));
    reg_clear_bits32(&GPIOC->OTYPER, 1UL << 13U);
    reg_write32(&GPIOC->BSRR, GPIO_BSRR_BS13); /* LED off */
}

uint32_t board_clock_hz(board_clk_t clk) {
    if (clk == BOARD_CLK_SYSCLK) {
        return SystemCoreClock;
    }
    if (clk == BOARD_CLK_HCLK) {
        return g_clk_hz[CLK_HCLK];
    }
    if (clk == BOARD_CLK_PCLK1) {
        return g_clk_hz[CLK_PCLK1];
    }
    if (clk == BOARD_CLK_PCLK2) {
        return g_clk_hz[CLK_PCLK2];
    }
    return 0UL; /* PCLK3/PCLK4 do not exist on F4 */
}

uint32_t board_periph_clock_hz(mdrv_periph_t p, uint8_t instance) {
    for (size_t i = 0U; i < BOARD_CLK_TABLE_LEN; i++) {
        if ((k_clk_table[i].periph == (uint8_t)p) && (k_clk_table[i].instance == instance)) {
            return g_clk_hz[k_clk_table[i].clk];
        }
    }
    return 0UL;
}

uint32_t board_tick_ms(void) {
    return g_tick_ms;
}

void board_pinmux(mdrv_periph_t p, uint8_t instance) {
    uint32_t port_mask = 0U;
    for (size_t i = 0U; i < BOARD_PIN_TABLE_LEN; i++) {
        if ((k_pin_table[i].periph == (uint8_t)p) && (k_pin_table[i].instance == instance)) {
            f4_gpio_af(k_pin_table[i].port, k_pin_table[i].pin, k_pin_table[i].af,
                       k_pin_table[i].open_drain != 0U, k_pin_table[i].pull);
            port_mask |= 1UL << k_pin_table[i].port;
        }
    }
    if ((port_mask & 0x1UL) != 0U) {
        (void)rcc_periph_enable(RCC_PERIPH_GPIOA);
    }
    if ((port_mask & 0x2UL) != 0U) {
        (void)rcc_periph_enable(RCC_PERIPH_GPIOB);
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
    reg_rmw32(&GPIOB->MODER, (0x3UL << (6U * 2U)) | (0x3UL << (7U * 2U)),
              (0x1UL << (6U * 2U)) | (0x1UL << (7U * 2U)));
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
