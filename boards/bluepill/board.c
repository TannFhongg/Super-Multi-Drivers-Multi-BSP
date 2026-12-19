/*
 * board.c — BluePill (STM32F103C8T6, Cortex-M3) BSP.
 *
 * Clock tree (RM0008 Rev 21 §7.2, §7.3; DS5319 Rev 20):
 *   HSE 8 MHz -> PLL x9 -> SYSCLK 72 MHz -> AHB /1 (HCLK 72 MHz)
 *   APB1 /2 -> PCLK1 36 MHz (max 36 MHz, RM0008 §7.2)
 *   APB2 /1 -> PCLK2 72 MHz (max 72 MHz)
 *   Flash latency 2 WS (RM0008 §3.3.3, 48 MHz < SYSCLK <= 72 MHz)
 *   SysTick: HCLK 72 MHz / 1000 = 72000 cycles per 1 ms tick.
 * If the HSE or PLL does not start within the bounded wait, the board stays on
 * HSI 8 MHz (all buses 8 MHz) and still brings up SysTick.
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
#include "core/irq_bindings.h"
#include "core/timeout.h"
#include "port/common/reg.h"
#include "port/common/rcc_periph.h"
#include "stm32f1xx.h"

/* Compile-time clock-tree constraints (RM0008 Rev 21 §7.2, §7.3; DS5319 Table 27). */
_Static_assert(BOARD_HSE_HZ >= 4000000UL && BOARD_HSE_HZ <= 16000000UL,
               "BluePill HSE must be 4-16 MHz (DS5319 Table 22)");
_Static_assert(BOARD_PLL_MUL >= 2U && BOARD_PLL_MUL <= 16U,
               "F1 PLLMUL range is x2..x16 (RM0008 RCC_CFGR.PLLMUL)");
_Static_assert((BOARD_PLL_MUL != 9U) ||
                   (((uint32_t)(BOARD_PLL_MUL - 2U) << RCC_CFGR_PLLMULL_Pos) == RCC_CFGR_PLLMULL9),
               "F1 PLLMUL=9 encoding must match RCC_CFGR_PLLMULL9");
_Static_assert(BOARD_SYSCLK_HZ == (BOARD_HSE_HZ * BOARD_PLL_MUL), "SYSCLK = HSE * PLLMUL");
_Static_assert(BOARD_SYSCLK_HZ <= 72000000UL, "F1 SYSCLK max 72 MHz (RM0008 RCC_CFGR.PLLMUL)");
_Static_assert(BOARD_HCLK_HZ == BOARD_SYSCLK_HZ, "BluePill HPRE = /1");
_Static_assert(BOARD_PCLK1_HZ <= 36000000UL, "F1 APB1 max 36 MHz (RM0008 §7.2)");
_Static_assert(BOARD_PCLK2_HZ <= 72000000UL, "F1 APB2 max 72 MHz (RM0008 §7.2)");
_Static_assert(BOARD_FLASH_LATENCY == 2U && BOARD_SYSCLK_HZ > 48000000UL &&
                   BOARD_SYSCLK_HZ <= 72000000UL,
               "F1 flash latency 2 WS for 48 MHz < SYSCLK <= 72 MHz (RM0008 §3.3.3)");

/* Bounded spin limits for startup waits (no SysTick yet). At HSI 8 MHz each
 * iteration is a few cycles; well above tSU(HSE) = 2 ms typ (DS5319 Table 22). */
#define BOARD_HSE_SPIN_LIMIT 400000UL
#define BOARD_PLL_SPIN_LIMIT 40000UL

/* Clock source indices for the per-instance lookup table. */
enum { CLK_HCLK = 0, CLK_PCLK1 = 1, CLK_PCLK2 = 2 };

typedef struct {
    uint8_t periph;   /* mdrv_periph_t */
    uint8_t instance; /* 1-based instance number */
    uint8_t clk;      /* CLK_* index */
} board_clk_entry_t;

typedef struct {
    uint8_t periph;
    uint8_t instance;
    uint8_t port; /* 0=A, 1=B, 2=C, 3=D */
    uint8_t pin;
    uint8_t cfg; /* F1 4-bit CNF:MODE nibble for CRL/CRH */
} board_pin_entry_t;

/* Peripheral -> bus clock (RM0008 §7.2: APB2 = USART1/SPI1; APB1 = USART2/3, SPI2,
 * I2C1/2, CAN1; AHB = DMA1). */
static const board_clk_entry_t k_clk_table[] = {
    {MDRV_PERIPH_UART, 1U, CLK_PCLK2},
    {MDRV_PERIPH_UART, 2U, CLK_PCLK1},
    {MDRV_PERIPH_UART, 3U, CLK_PCLK1},
    {MDRV_PERIPH_SPI, 1U, CLK_PCLK2},
    {MDRV_PERIPH_SPI, 2U, CLK_PCLK1},
    {MDRV_PERIPH_I2C, 1U, CLK_PCLK1},
    {MDRV_PERIPH_I2C, 2U, CLK_PCLK1},
    {MDRV_PERIPH_DMA, 1U, CLK_HCLK},
    {MDRV_PERIPH_CAN, 1U, CLK_PCLK1},
};

/* Default pin mappings, no AFIO remap (RM0008 §9.3, DS5319 Table 5).
 * F1 nibble: AF push-pull 50 MHz = 0xB, input floating = 0x4, AF open-drain = 0xF. */
static const board_pin_entry_t k_pin_table[] = {
    /* USART1 PA9 TX, PA10 RX; USART2 PA2 TX, PA3 RX; USART3 PB10 TX, PB11 RX */
    {MDRV_PERIPH_UART, 1U, 0U, 9U, 0xBU},
    {MDRV_PERIPH_UART, 1U, 0U, 10U, 0x4U},
    {MDRV_PERIPH_UART, 2U, 0U, 2U, 0xBU},
    {MDRV_PERIPH_UART, 2U, 0U, 3U, 0x4U},
    {MDRV_PERIPH_UART, 3U, 1U, 10U, 0xBU},
    {MDRV_PERIPH_UART, 3U, 1U, 11U, 0x4U},
    /* SPI1 PA5/PA6/PA7; SPI2 PB13/PB14/PB15 */
    {MDRV_PERIPH_SPI, 1U, 0U, 5U, 0xBU},
    {MDRV_PERIPH_SPI, 1U, 0U, 6U, 0x4U},
    {MDRV_PERIPH_SPI, 1U, 0U, 7U, 0xBU},
    {MDRV_PERIPH_SPI, 2U, 1U, 13U, 0xBU},
    {MDRV_PERIPH_SPI, 2U, 1U, 14U, 0x4U},
    {MDRV_PERIPH_SPI, 2U, 1U, 15U, 0xBU},
    /* I2C1 PB6/PB7; I2C2 PB10/PB11 (conflicts with USART3) */
    {MDRV_PERIPH_I2C, 1U, 1U, 6U, 0xFU},
    {MDRV_PERIPH_I2C, 1U, 1U, 7U, 0xFU},
    {MDRV_PERIPH_I2C, 2U, 1U, 10U, 0xFU},
    {MDRV_PERIPH_I2C, 2U, 1U, 11U, 0xFU},
    /* CAN1 PA11 RX, PA12 TX (shares pins with USB) */
    {MDRV_PERIPH_CAN, 1U, 0U, 11U, 0x4U},
    {MDRV_PERIPH_CAN, 1U, 0U, 12U, 0xBU},
};

#define BOARD_CLK_TABLE_LEN (sizeof(k_clk_table) / sizeof(k_clk_table[0]))
#define BOARD_PIN_TABLE_LEN (sizeof(k_pin_table) / sizeof(k_pin_table[0]))

/* Defined by the linker script and startup.c. */
extern uint32_t _estack;

/* CMSIS-Core expects this symbol; the BSP owns the clock tree (no vendor system file). */
uint32_t SystemCoreClock = BOARD_SYSCLK_HZ;

static volatile uint32_t g_tick_ms;
static uint32_t g_clk_hz[3] = {BOARD_HCLK_HZ, BOARD_PCLK1_HZ, BOARD_PCLK2_HZ};

static GPIO_TypeDef *const g_gpio_ports[4] = {GPIOA, GPIOB, GPIOC, GPIOD};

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

/* Configure one F1 GPIO pin: CRL/CRH 4-bit nibble = CNF[1:0]:MODE[1:0] (RM0008 §9.2.1-§9.2.2). */
static void f1_gpio_config(uint8_t port_idx, uint8_t pin, uint8_t mode_cfg) {
    if ((port_idx >= 4U) || (pin >= 16U)) {
        return;
    }
    GPIO_TypeDef *port = g_gpio_ports[port_idx];
    uint32_t shift = (uint32_t)((pin < 8U ? pin : (uint8_t)(pin - 8U)) * 4U);
    uint32_t mask = 0xFUL << shift;
    uint32_t val = (uint32_t)(mode_cfg & 0x0FU) << shift;
    if (pin < 8U) {
        reg_rmw32(&port->CRL, mask, val);
    } else {
        reg_rmw32(&port->CRH, mask, val);
    }
}

static bool spin_until_masked_eq(const volatile uint32_t *reg, uint32_t mask, uint32_t expected,
                                 uint32_t limit) {
    for (uint32_t i = 0U; i < limit; i++) {
        if ((reg_read32(reg) & mask) == expected) {
            return true;
        }
    }
    return false;
}

/* ---------------- clock tree ---------------- */

static void bluepill_clock_set(uint32_t hz) {
    g_clk_hz[CLK_HCLK] = hz;
    g_clk_hz[CLK_PCLK1] = hz;
    g_clk_hz[CLK_PCLK2] = hz;
    SystemCoreClock = hz;
}

static bool bluepill_clock_fallback(void) {
    /* Confirm HSI ready and SWS == HSI BEFORE changing prescalers or lowering
     * flash latency (RM0008 §7.3.1-§7.3.2, §3.3.3). */
    reg_set_bits32(&RCC->CR, RCC_CR_HSION);
    if (!spin_until_masked_eq(&RCC->CR, RCC_CR_HSIRDY, RCC_CR_HSIRDY, BOARD_HSE_SPIN_LIMIT)) {
        bluepill_clock_set(0UL);
        return false;
    }
    reg_rmw32(&RCC->CFGR, RCC_CFGR_SW_Msk, RCC_CFGR_SW_HSI);
    if (!spin_until_masked_eq(&RCC->CFGR, RCC_CFGR_SWS_Msk, RCC_CFGR_SWS_HSI,
                              BOARD_PLL_SPIN_LIMIT)) {
        bluepill_clock_set(0UL);
        return false;
    }
    reg_rmw32(&RCC->CFGR, RCC_CFGR_HPRE_Msk | RCC_CFGR_PPRE1_Msk | RCC_CFGR_PPRE2_Msk,
              RCC_CFGR_HPRE_DIV1 | RCC_CFGR_PPRE1_DIV1 | RCC_CFGR_PPRE2_DIV1);
    reg_rmw32(&FLASH->ACR, FLASH_ACR_LATENCY_Msk, 0U);
    (void)reg_read32(&FLASH->ACR);
    reg_clear_bits32(&RCC->CR, RCC_CR_PLLON | RCC_CR_HSEON);
    bluepill_clock_set(8000000UL);
    return true;
}

static bool bluepill_hse_start(void) {
    /* Start HSE (RM0008 §7.3.1 RCC_CR.HSEON / HSERDY). */
    reg_set_bits32(&RCC->CR, RCC_CR_HSEON);
    if (spin_until_masked_eq(&RCC->CR, RCC_CR_HSERDY, RCC_CR_HSERDY, BOARD_HSE_SPIN_LIMIT)) {
        return true;
    }
    reg_clear_bits32(&RCC->CR, RCC_CR_HSEON);
    return false;
}

static bool bluepill_pll_start(void) {
    /* PLL: HSE x BOARD_PLL_MUL (RM0008 §7.3.2: PLLMUL = factor - 2); wait PLLRDY. */
    reg_rmw32(&RCC->CFGR, RCC_CFGR_PLLSRC_Msk | RCC_CFGR_PLLXTPRE_Msk | RCC_CFGR_PLLMULL_Msk,
              RCC_CFGR_PLLSRC | ((uint32_t)(BOARD_PLL_MUL - 2U) << RCC_CFGR_PLLMULL_Pos));
    reg_set_bits32(&RCC->CR, RCC_CR_PLLON);
    if (!spin_until_masked_eq(&RCC->CR, RCC_CR_PLLRDY, RCC_CR_PLLRDY, BOARD_PLL_SPIN_LIMIT)) {
        reg_clear_bits32(&RCC->CR, RCC_CR_PLLON);
        return false;
    }
    /* Set bus prescalers after PLLRDY and before SW=PLL (RM0008 §7.2 APB1 <= 36 MHz). */
    reg_rmw32(&RCC->CFGR, RCC_CFGR_HPRE_Msk | RCC_CFGR_PPRE1_Msk | RCC_CFGR_PPRE2_Msk,
              RCC_CFGR_HPRE_DIV1 | RCC_CFGR_PPRE1_DIV2 | RCC_CFGR_PPRE2_DIV1);
    return true;
}

static bool bluepill_clock_init(void) {
    bool on_hsi = (reg_read32(&RCC->CFGR) & RCC_CFGR_SWS_Msk) == RCC_CFGR_SWS_HSI;
    bool pll_on = (reg_read32(&RCC->CR) & RCC_CR_PLLON) != 0U;
    if ((!on_hsi || pll_on) && !bluepill_clock_fallback()) {
        return false;
    }
    if (!bluepill_hse_start()) {
        (void)bluepill_clock_fallback();
        return false;
    }
    /* Flash latency 2 WS + prefetch before raising SYSCLK (RM0008 §3.3.3). */
    reg_rmw32(&FLASH->ACR, FLASH_ACR_LATENCY_Msk, BOARD_FLASH_LATENCY << FLASH_ACR_LATENCY_Pos);
    reg_set_bits32(&FLASH->ACR, FLASH_ACR_PRFTBE);
    (void)reg_read32(&FLASH->ACR);

    if (!bluepill_pll_start()) {
        (void)bluepill_clock_fallback();
        return false;
    }
    /* Switch SYSCLK to PLL and confirm SWS == PLL (RM0008 §7.3.2 SW/SWS). */
    reg_rmw32(&RCC->CFGR, RCC_CFGR_SW_Msk, RCC_CFGR_SW_PLL);
    if (!spin_until_masked_eq(&RCC->CFGR, RCC_CFGR_SWS_Msk, RCC_CFGR_SWS_PLL,
                              BOARD_PLL_SPIN_LIMIT)) {
        (void)bluepill_clock_fallback();
        return false;
    }
    g_clk_hz[CLK_HCLK] = BOARD_HCLK_HZ;
    g_clk_hz[CLK_PCLK1] = BOARD_PCLK1_HZ;
    g_clk_hz[CLK_PCLK2] = BOARD_PCLK2_HZ;
    SystemCoreClock = BOARD_SYSCLK_HZ;
    return true;
}

static void systick_init(uint32_t hclk_hz) {
    /* 1 ms tick from the processor clock (PM0056 SysTick; RM0008 §7.2.6). */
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
    if (g_clk_hz[CLK_HCLK] >= 1000UL) {
        systick_init(g_clk_hz[CLK_HCLK]);
    } else {
        SysTick->CTRL = 0UL;
    }

    /* Status LED on PC13: output push-pull 2 MHz (MODE=10, CNF=00), active low. */
    (void)rcc_periph_enable(RCC_PERIPH_GPIOC);
    f1_gpio_config(BOARD_LED_GPIO_PORT, BOARD_LED_PIN, 0x2U);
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
    return 0UL; /* PCLK3/PCLK4 do not exist on F1 */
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
            f1_gpio_config(k_pin_table[i].port, k_pin_table[i].pin, k_pin_table[i].cfg);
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
