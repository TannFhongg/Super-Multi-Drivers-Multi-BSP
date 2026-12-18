/*
 * board.c — H743VIT6 (STM32H743VIT6, LQFP100, Cortex-M7) BSP.
 *
 * Board assumption: WeAct Studio STM32H7xx CoreBoard V1.2 (ADR-0010): 25 MHz HSE,
 * LED PE3 (active high), USB-C on PA11/PA12.
 *
 * Clock tree (RM0433 Rev 9 §8.5, §8.7; DS12110 Rev 11 Table 112):
 *   HSE 25 MHz -> PLL1: DIVM1=5 -> 5 MHz; x DIVN1=192 -> VCO 960 MHz (wide range);
 *   DIVP1=2 -> pll1_p_ck 480 MHz (SYSCLK, VOS0); DIVQ1=8 -> pll1_q_ck 120 MHz.
 *   D1CPRE /1 -> CPU 480 MHz; HPRE /2 -> HCLK 240 MHz;
 *   D2PPRE1 /2 -> PCLK1 120 MHz; D2PPRE2 /2 -> PCLK2 120 MHz;
 *   D1PPRE /2 -> PCLK3 120 MHz; D3PPRE /4 -> PCLK4 60 MHz.
 *   VOS1 -> SYSCFG_PWRCR.ODEN=1 -> VOS0 (required for 480 MHz, RM0433 §6.4.4).
 *   Flash latency 4 WS, WRHIGHFREQ=10b (RM0433 Table 17, VOS0, 225-240 MHz).
 *   Kernel clocks (RM0433 Table 60, §8.7.20-§8.7.22):
 *     I2C1-3 = rcc_pclk1 (120 MHz); I2C4 = rcc_pclk4 (60 MHz);
 *     SPI1-3 = pll1_q_ck (120 MHz); SPI4-5 = rcc_pclk2 (120 MHz); SPI6 = rcc_pclk4 (60 MHz);
 *     USART1/6 = rcc_pclk2 (120 MHz); USART2/3, UART4/5/7/8 = rcc_pclk1 (120 MHz);
 *     FDCAN1/2 = pll1_q_ck (120 MHz, FDCANSEL=01).
 *   SysTick: CPU clock (rcc_c_ck) 480 MHz / 1000 = 480000 cycles per 1 ms tick.
 * If the HSE or PLL1 fails to lock, the board stays on HSI 64 MHz (HSIDIV=/1)
 * with all prescalers /1 and reports 64 MHz from board_clock_hz().
 *
 * Pin/AF choices: docs/design/clock-tree-h743vit6.md.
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
#include "stm32h7xx.h"

/* Compile-time clock-tree constraints (RM0433 Rev 9 §8.7.12; DS12110 Rev 11). */
_Static_assert(BOARD_HSE_HZ >= 4000000UL && BOARD_HSE_HZ <= 48000000UL,
               "H743 HSE must be 4-48 MHz (DS12110 Table 34)");
_Static_assert(BOARD_PLL1_M >= 1U && BOARD_PLL1_M <= 63U, "DIVM1 range 1..63");
_Static_assert((BOARD_HSE_HZ / BOARD_PLL1_M) >= 1000000UL &&
                   (BOARD_HSE_HZ / BOARD_PLL1_M) <= 16000000UL,
               "PLL1 ref must be 1..16 MHz (RM0433 §8.7.13 DIVN1)");
_Static_assert(BOARD_PLL1_RGE == 2U && (BOARD_HSE_HZ / BOARD_PLL1_M) >= 4000000UL &&
                   (BOARD_HSE_HZ / BOARD_PLL1_M) <= 8000000UL,
               "PLL1RGE=10b requires ref 4..8 MHz (RM0433 §8.7.12)");
_Static_assert(BOARD_PLL1_N >= 4U && BOARD_PLL1_N <= 512U, "DIVN1 range 4..512");
_Static_assert((BOARD_HSE_HZ / BOARD_PLL1_M) * BOARD_PLL1_N >= 192000000UL &&
                   (BOARD_HSE_HZ / BOARD_PLL1_M) * BOARD_PLL1_N <= 960000000UL,
               "PLL1 VCO wide range 192..960 MHz (RM0433 §8.7.13)");
_Static_assert((BOARD_PLL1_P >= 2U) && ((BOARD_PLL1_P % 2U) == 0U) && (BOARD_PLL1_P <= 128U),
               "DIVP1 must be an even factor 2..128 (RM0433 §8.7.13)");
_Static_assert(BOARD_CPU_HZ == ((BOARD_HSE_HZ / BOARD_PLL1_M) * BOARD_PLL1_N) / BOARD_PLL1_P,
               "CPU clock = VCO / DIVP1");
_Static_assert(BOARD_PLL1_Q_HZ == ((BOARD_HSE_HZ / BOARD_PLL1_M) * BOARD_PLL1_N) / BOARD_PLL1_Q,
               "pll1_q_ck = VCO / DIVQ1");
_Static_assert(BOARD_SYSCLK_HZ <= 480000000UL, "H743 max SYSCLK 480 MHz at VOS0 (DS12110 Table 112)");
_Static_assert(BOARD_HCLK_HZ <= 240000000UL, "H743 max HCLK 240 MHz at VOS0 (DS12110 Table 112)");
_Static_assert(BOARD_PCLK1_HZ <= 120000000UL && BOARD_PCLK2_HZ <= 120000000UL &&
                   BOARD_PCLK3_HZ <= 120000000UL && BOARD_PCLK4_HZ <= 120000000UL,
               "H743 APB max 120 MHz at VOS0 (DS12110 Table 112)");
_Static_assert(BOARD_FLASH_LATENCY == 4U && BOARD_HCLK_HZ > 225000000UL &&
                   BOARD_HCLK_HZ <= 240000000UL && BOARD_FLASH_WRHIGHFREQ == 2U,
               "H743 VOS0 flash latency 4 WS, WRHIGHFREQ=10b for 225-240 MHz (RM0433 Table 17)");

#define BOARD_HSE_SPIN_LIMIT 600000UL
#define BOARD_PLL_SPIN_LIMIT 60000UL

extern uint32_t _estack;

/* CMSIS-Core symbol; BSP owns the clock tree (no vendor system file). */
uint32_t SystemCoreClock = BOARD_CPU_HZ;

static volatile uint32_t g_tick_ms;
static uint32_t g_cpu_hz = BOARD_CPU_HZ;
static uint32_t g_hclk_hz = BOARD_HCLK_HZ;
static uint32_t g_pclk1_hz = BOARD_PCLK1_HZ;
static uint32_t g_pclk2_hz = BOARD_PCLK2_HZ;
static uint32_t g_pclk3_hz = BOARD_PCLK3_HZ;
static uint32_t g_pclk4_hz = BOARD_PCLK4_HZ;
static uint32_t g_pll1_q_hz = BOARD_PLL1_Q_HZ;

static GPIO_TypeDef *const g_gpio_ports[11] = {GPIOA, GPIOB, GPIOC, GPIOD, GPIOE,
                                               GPIOF, GPIOG, GPIOH, GPIOI, GPIOJ, GPIOK};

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

/* Configure one H7 GPIO pin as alternate function (RM0433 §11; DS12110 Table 10). */
static void h7_gpio_af(uint8_t port_idx, uint8_t pin, uint8_t af, bool open_drain, uint8_t pull) {
    if ((port_idx >= 11U) || (pin >= 16U)) {
        return;
    }
    GPIO_TypeDef *port = g_gpio_ports[port_idx];
    uint32_t shift2 = (uint32_t)pin * 2U;
    uint32_t shift4 = (uint32_t)(pin < 8U ? pin : (uint8_t)(pin - 8U)) * 4U;
    reg_rmw32(&port->MODER, 0x3UL << shift2, 0x2UL << shift2);
    reg_rmw32(&port->PUPDR, 0x3UL << shift2, (uint32_t)pull << shift2);
    reg_rmw32(&port->OTYPER, 1UL << pin, open_drain ? (1UL << pin) : 0UL);
    reg_rmw32(&port->OSPEEDR, 0x3UL << shift2, 0x3UL << shift2);
    /* CMSIS device headers expose the two AF registers as AFR[0]=AFRL, AFR[1]=AFRH. */
    if (pin < 8U) {
        reg_rmw32(&port->AFR[0], 0xFUL << shift4, (uint32_t)af << shift4);
    } else {
        reg_rmw32(&port->AFR[1], 0xFUL << shift4, (uint32_t)af << shift4);
    }
}

static void h7_dma_mpu_config(void) {
    /* Region 0: SRAM1 128 KB at 0x30000000, normal memory, non-cacheable
     * (TEX=001, C=0, B=0 -> Normal, non-cacheable), full access, executable.
     * ARMv7-M MPU (PM0214 §B3.5): RASR TEX/C/B, S=0, AP=011, size=128 KB. */
    ARM_MPU_Disable();
    ARM_MPU_SetRegion(
        ARM_MPU_RBAR(0U, BOARD_MPU_DMA_REGION_BASE),
        ARM_MPU_RASR(0U, ARM_MPU_AP_FULL, 1U /* TEX=001 non-cacheable */, 0U /* S */, 0U /* C */,
                     0U /* B */, 0U /* SRD */, BOARD_MPU_DMA_REGION_SIZE));
    ARM_MPU_Enable(MPU_CTRL_PRIVDEFENA_Msk);
}

/* ---------------- clock tree ---------------- */

static void h7_clock_fallback(void) {
    /* HSI 64 MHz (HSIDIV=/1), all prescalers /1, flash latency 4 WS (safe for 64 MHz). */
    reg_rmw32(&RCC->CFGR, RCC_CFGR_SW_Msk, RCC_CFGR_SW_HSI);
    reg_rmw32(&RCC->D1CFGR, RCC_D1CFGR_D1CPRE_Msk | RCC_D1CFGR_HPRE_Msk | RCC_D1CFGR_D1PPRE_Msk,
              RCC_D1CFGR_D1CPRE_DIV1);
    reg_rmw32(&RCC->D2CFGR, RCC_D2CFGR_D2PPRE1_Msk | RCC_D2CFGR_D2PPRE2_Msk, 0UL);
    reg_rmw32(&RCC->D3CFGR, RCC_D3CFGR_D3PPRE_Msk, 0UL);
    reg_rmw32(&FLASH->ACR, FLASH_ACR_LATENCY_Msk | FLASH_ACR_WRHIGHFREQ_Msk,
              BOARD_FLASH_LATENCY << FLASH_ACR_LATENCY_Pos);
    g_cpu_hz = 64000000UL;
    g_hclk_hz = 64000000UL;
    g_pclk1_hz = 64000000UL;
    g_pclk2_hz = 64000000UL;
    g_pclk3_hz = 64000000UL;
    g_pclk4_hz = 64000000UL;
    g_pll1_q_hz = 64000000UL; /* pll1_q_ck unavailable; report HSI so no driver assumes 120 MHz */
    SystemCoreClock = g_cpu_hz;
}

static bool h7_clock_init(void) {
    /* 1. Start HSE and wait HSERDY (RM0433 §8.7.2 RCC_CR). */
    reg_set_bits32(&RCC->CR, RCC_CR_HSEON);
    if (!spin_until_bits_set(&RCC->CR, RCC_CR_HSERDY, BOARD_HSE_SPIN_LIMIT)) {
        reg_clear_bits32(&RCC->CR, RCC_CR_HSEON);
        h7_clock_fallback();
        return false;
    }

    /* 2. Voltage scaling VOS1 -> ODEN -> VOS0 (RM0433 §6.4.4 "VOS0 activation").
     *    PWR is implicitly allocated on H7; SYSCFG needs APB4ENR.SYSCFGEN. */
    reg_rmw32(&PWR->D3CR, PWR_D3CR_VOS_Msk, PWR_D3CR_VOS_1 | PWR_D3CR_VOS_0); /* VOS1 */
    if (!spin_until_bits_set(&PWR->D3CR, PWR_D3CR_VOSRDY, BOARD_HSE_SPIN_LIMIT)) {
        h7_clock_fallback();
        return false;
    }
    reg_set_bits32(&RCC->APB4ENR, RCC_APB4ENR_SYSCFGEN);
    reg_set_bits32(&SYSCFG->PWRCR, SYSCFG_PWRCR_ODEN);
    if (!spin_until_bits_set(&PWR->CSR1, PWR_CSR1_ACTVOSRDY, BOARD_HSE_SPIN_LIMIT)) {
        h7_clock_fallback();
        return false;
    }

    /* 3. Flash latency 4 WS + WRHIGHFREQ=10b before raising the clock (RM0433 §4.3.8). */
    reg_rmw32(&FLASH->ACR, FLASH_ACR_LATENCY_Msk | FLASH_ACR_WRHIGHFREQ_Msk,
              (BOARD_FLASH_LATENCY << FLASH_ACR_LATENCY_Pos) |
                  (BOARD_FLASH_WRHIGHFREQ << FLASH_ACR_WRHIGHFREQ_Pos));
    (void)reg_read32(&FLASH->ACR);

    /* 4. PLL1 source and prescaler (RM0433 §8.7.11 RCC_PLLCKSELR): HSE, DIVM1. */
    reg_rmw32(&RCC->PLLCKSELR, RCC_PLLCKSELR_PLLSRC_Msk | RCC_PLLCKSELR_DIVM1_Msk,
              RCC_PLLCKSELR_PLLSRC_HSE | ((uint32_t)BOARD_PLL1_M << RCC_PLLCKSELR_DIVM1_Pos));

    /* 5. PLL1 config: integer mode (FRACEN=0), PLL1RGE, wide VCO, enable P/Q outputs
     *    (RM0433 §8.7.12 RCC_PLLCFGR, "PLL initialization phase"). */
    reg_rmw32(&RCC->PLLCFGR,
              RCC_PLLCFGR_PLL1RGE_Msk | RCC_PLLCFGR_PLL1VCOSEL_Msk | RCC_PLLCFGR_PLL1FRACEN_Msk |
                  RCC_PLLCFGR_DIVP1EN_Msk | RCC_PLLCFGR_DIVQ1EN_Msk,
              ((uint32_t)BOARD_PLL1_RGE << RCC_PLLCFGR_PLL1RGE_Pos) |
                  RCC_PLLCFGR_DIVP1EN | RCC_PLLCFGR_DIVQ1EN);

    /* 6. PLL1 dividers (RM0433 §8.7.13 RCC_PLL1DIVR): encoded as factor - 1. */
    reg_rmw32(&RCC->PLL1DIVR,
              RCC_PLL1DIVR_N1_Msk | RCC_PLL1DIVR_P1_Msk | RCC_PLL1DIVR_Q1_Msk | RCC_PLL1DIVR_R1_Msk,
              ((uint32_t)(BOARD_PLL1_N - 1U) << RCC_PLL1DIVR_N1_Pos) |
                  ((uint32_t)(BOARD_PLL1_P - 1U) << RCC_PLL1DIVR_P1_Pos) |
                  ((uint32_t)(BOARD_PLL1_Q - 1U) << RCC_PLL1DIVR_Q1_Pos));

    /* 7. Enable PLL1 and wait PLL1RDY. */
    reg_set_bits32(&RCC->CR, RCC_CR_PLL1ON);
    if (!spin_until_bits_set(&RCC->CR, RCC_CR_PLL1RDY, BOARD_PLL_SPIN_LIMIT)) {
        reg_clear_bits32(&RCC->CR, RCC_CR_PLL1ON);
        h7_clock_fallback();
        return false;
    }

    /* 8. Bus prescalers before switching SYSCLK (RM0433 §8.7.8-§8.7.10):
     *    D1CPRE=/1, HPRE=/2, D1PPRE=/2, D2PPRE1=/2, D2PPRE2=/2, D3PPRE=/4. */
    reg_rmw32(&RCC->D1CFGR, RCC_D1CFGR_D1CPRE_Msk | RCC_D1CFGR_HPRE_Msk | RCC_D1CFGR_D1PPRE_Msk,
              RCC_D1CFGR_D1CPRE_DIV1 | RCC_D1CFGR_HPRE_DIV2 | RCC_D1CFGR_D1PPRE_DIV2);
    reg_rmw32(&RCC->D2CFGR, RCC_D2CFGR_D2PPRE1_Msk | RCC_D2CFGR_D2PPRE2_Msk,
              RCC_D2CFGR_D2PPRE1_DIV2 | RCC_D2CFGR_D2PPRE2_DIV2);
    reg_rmw32(&RCC->D3CFGR, RCC_D3CFGR_D3PPRE_Msk, RCC_D3CFGR_D3PPRE_DIV4);

    /* 9. Kernel clock muxes (RM0433 Table 60, §8.7.20-§8.7.22): keep reset defaults
     *    for I2C/SPI4-6/USART and select pll1_q_ck for SPI1-3 and FDCAN1/2. */
    reg_rmw32(&RCC->D2CCIP1R, RCC_D2CCIP1R_SPI123SEL_Msk | RCC_D2CCIP1R_FDCANSEL_Msk,
              0UL /* SPI123SEL=000 pll1_q_ck */ | (1UL << RCC_D2CCIP1R_FDCANSEL_Pos));
    reg_rmw32(&RCC->D2CCIP2R,
              RCC_D2CCIP2R_I2C123SEL_Msk | RCC_D2CCIP2R_USART16SEL_Msk |
                  RCC_D2CCIP2R_USART28SEL_Msk,
              0UL); /* I2C123=pclk1, USART16=pclk2, USART234578=pclk1 */
    reg_rmw32(&RCC->D3CCIPR, RCC_D3CCIPR_I2C4SEL_Msk | RCC_D3CCIPR_SPI6SEL_Msk, 0UL);

    /* 10. Switch SYSCLK to PLL1 and wait SWS == PLL1. */
    reg_rmw32(&RCC->CFGR, RCC_CFGR_SW_Msk, RCC_CFGR_SW_PLL1);
    if (!spin_until_bits_set(&RCC->CFGR, RCC_CFGR_SWS_Msk, BOARD_PLL_SPIN_LIMIT) ||
        ((reg_read32(&RCC->CFGR) & RCC_CFGR_SWS_Msk) != RCC_CFGR_SWS_PLL1)) {
        h7_clock_fallback();
        return false;
    }

    g_cpu_hz = BOARD_CPU_HZ;
    g_hclk_hz = BOARD_HCLK_HZ;
    g_pclk1_hz = BOARD_PCLK1_HZ;
    g_pclk2_hz = BOARD_PCLK2_HZ;
    g_pclk3_hz = BOARD_PCLK3_HZ;
    g_pclk4_hz = BOARD_PCLK4_HZ;
    g_pll1_q_hz = BOARD_PLL1_Q_HZ;
    SystemCoreClock = g_cpu_hz;
    return true;
}

static void systick_init(uint32_t cpu_hz) {
    /* SysTick clock source on H7 is the CPU clock rcc_c_ck (RM0433 §19.1.1). */
    uint32_t reload = (cpu_hz / 1000UL) - 1UL;
    SysTick->CTRL = 0UL;
    SysTick->LOAD = reload & SysTick_LOAD_RELOAD_Msk;
    SysTick->VAL = 0UL;
    SysTick->CTRL = SysTick_CTRL_CLKSOURCE_Msk | SysTick_CTRL_TICKINT_Msk | SysTick_CTRL_ENABLE_Msk;
}

/* ---------------- board contract ---------------- */

void board_early_init(void) {
    /* RM0433 §6.4.2, §6.8.4: after POR the supply configuration in PWR_CR3 must be
     * programmed (LDO mode) and ACTVOSRDY must be 1 before RAM writes or VOS changes
     * are allowed (Run* mode). The lower byte of PWR_CR3 is write-once. */
    if ((reg_read32(&PWR->CSR1) & PWR_CSR1_ACTVOSRDY) == 0U) {
        reg_rmw32(&PWR->CR3, PWR_CR3_LDOEN_Msk | PWR_CR3_BYPASS_Msk | PWR_CR3_SCUEN_Msk,
                  PWR_CR3_LDOEN_Msk);
        for (uint32_t i = 0U; i < BOARD_HSE_SPIN_LIMIT; i++) {
            if ((reg_read32(&PWR->CSR1) & PWR_CSR1_ACTVOSRDY) != 0U) {
                break;
            }
        }
    }
}

void board_init(void) {
    h7_dma_mpu_config();
    (void)h7_clock_init();

    NVIC_SetPriority(SysTick_IRQn, 15U);
    systick_init(g_cpu_hz);

    /* Status LED PE3: output push-pull, high speed, active high (WeAct CoreBoard). */
    (void)rcc_periph_enable(RCC_PERIPH_GPIOE);
    reg_rmw32(&GPIOE->MODER, 0x3UL << (3U * 2U), 0x1UL << (3U * 2U));
    reg_clear_bits32(&GPIOE->OTYPER, 1UL << 3U);
    reg_write32(&GPIOE->BSRR, GPIO_BSRR_BR3); /* LED off */
}

uint32_t board_clock_hz(board_clk_t clk) {
    switch (clk) {
    case BOARD_CLK_SYSCLK:
        return g_cpu_hz; /* CPU clock after D1CPRE */
    case BOARD_CLK_HCLK:
        return g_hclk_hz;
    case BOARD_CLK_PCLK1:
        return g_pclk1_hz;
    case BOARD_CLK_PCLK2:
        return g_pclk2_hz;
    case BOARD_CLK_PCLK3:
        return g_pclk3_hz;
    case BOARD_CLK_PCLK4:
        return g_pclk4_hz;
    case BOARD_CLK_COUNT:
    default:
        return 0UL;
    }
}

uint32_t board_periph_clock_hz(mdrv_periph_t p, uint8_t instance) {
    switch (p) {
    case MDRV_PERIPH_I2C:
        if ((instance >= 1U) && (instance <= 3U)) {
            return g_pclk1_hz; /* I2C123SEL=000 -> rcc_pclk1 */
        }
        if (instance == 4U) {
            return g_pclk4_hz; /* I2C4SEL=00 -> rcc_pclk4 */
        }
        return 0UL;
    case MDRV_PERIPH_SPI:
        if ((instance >= 1U) && (instance <= 3U)) {
            return g_pll1_q_hz; /* SPI123SEL=000 -> pll1_q_ck */
        }
        if ((instance == 4U) || (instance == 5U)) {
            return g_pclk2_hz; /* SPI45SEL=000 -> rcc_pclk2 */
        }
        if (instance == 6U) {
            return g_pclk4_hz; /* SPI6SEL=000 -> rcc_pclk4 */
        }
        return 0UL;
    case MDRV_PERIPH_UART:
        if ((instance == 1U) || (instance == 6U)) {
            return g_pclk2_hz; /* USART16SEL=000 -> rcc_pclk2 */
        }
        if ((instance >= 2U) && (instance <= 8U)) {
            return g_pclk1_hz; /* USART234578SEL=000 -> rcc_pclk1 */
        }
        return 0UL;
    case MDRV_PERIPH_DMA:
        return (instance <= 1U) ? g_hclk_hz : 0UL;
    case MDRV_PERIPH_CAN:
        if ((instance == 1U) || (instance == 2U)) {
            return g_pll1_q_hz; /* FDCANSEL=01 -> pll1_q_ck */
        }
        return 0UL;
    case MDRV_PERIPH_COUNT:
    default:
        return 0UL;
    }
}

uint32_t board_tick_ms(void) {
    return g_tick_ms;
}

void board_pinmux(mdrv_periph_t p, uint8_t instance) {
    /* AF numbers from DS12110 Rev 11 Table 10; LQFP100-bonded pins only.
     * Kernel-clock muxes are already configured in board_init(). */
    switch (p) {
    case MDRV_PERIPH_UART:
        (void)rcc_periph_enable(RCC_PERIPH_GPIOA);
        (void)rcc_periph_enable(RCC_PERIPH_GPIOB);
        if (instance == 1U) { /* PA9 TX, PA10 RX, AF7 */
            h7_gpio_af(0U, 9U, 7U, false, 0U);
            h7_gpio_af(0U, 10U, 7U, false, 1U);
        } else if (instance == 2U) { /* PA2 TX, PA3 RX, AF7 */
            h7_gpio_af(0U, 2U, 7U, false, 0U);
            h7_gpio_af(0U, 3U, 7U, false, 1U);
        } else if (instance == 3U) { /* PB10 TX, PB11 RX, AF7 */
            h7_gpio_af(1U, 10U, 7U, false, 0U);
            h7_gpio_af(1U, 11U, 7U, false, 1U);
        } else if (instance == 6U) { /* PC6 TX, PC7 RX, AF7 */
            (void)rcc_periph_enable(RCC_PERIPH_GPIOC);
            h7_gpio_af(2U, 6U, 7U, false, 0U);
            h7_gpio_af(2U, 7U, 7U, false, 1U);
        } else if (instance == 7U) { /* PE8 TX, PE7 RX, AF7 */
            (void)rcc_periph_enable(RCC_PERIPH_GPIOE);
            h7_gpio_af(4U, 8U, 7U, false, 0U);
            h7_gpio_af(4U, 7U, 7U, false, 1U);
        }
        break;
    case MDRV_PERIPH_SPI:
        (void)rcc_periph_enable(RCC_PERIPH_GPIOA);
        (void)rcc_periph_enable(RCC_PERIPH_GPIOB);
        if (instance == 1U) { /* PA5 SCK, PA6 MISO, PA7 MOSI, AF5 */
            h7_gpio_af(0U, 5U, 5U, false, 0U);
            h7_gpio_af(0U, 6U, 5U, false, 0U);
            h7_gpio_af(0U, 7U, 5U, false, 0U);
        } else if (instance == 2U) { /* PB13 SCK, PB14 MISO, PB15 MOSI, AF5 */
            h7_gpio_af(1U, 13U, 5U, false, 0U);
            h7_gpio_af(1U, 14U, 5U, false, 0U);
            h7_gpio_af(1U, 15U, 5U, false, 0U);
        }
        break;
    case MDRV_PERIPH_I2C:
        (void)rcc_periph_enable(RCC_PERIPH_GPIOB);
        if (instance == 1U) { /* PB6 SCL, PB7 SDA, AF4 open-drain */
            h7_gpio_af(1U, 6U, 4U, true, 1U);
            h7_gpio_af(1U, 7U, 4U, true, 1U);
        } else if (instance == 2U) { /* PB10 SCL, PB11 SDA, AF4 open-drain */
            h7_gpio_af(1U, 10U, 4U, true, 1U);
            h7_gpio_af(1U, 11U, 4U, true, 1U);
        }
        break;
    case MDRV_PERIPH_CAN:
        if (instance == 1U) { /* FDCAN1: PA11 RX, PA12 TX, AF9 (shares pins with USB-C) */
            (void)rcc_periph_enable(RCC_PERIPH_GPIOA);
            h7_gpio_af(0U, 11U, 9U, false, 0U);
            h7_gpio_af(0U, 12U, 9U, false, 0U);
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
    /* PE3 is active high: lit = output high (BSRR.BS3). */
    if (on) {
        reg_write32(&GPIOE->BSRR, GPIO_BSRR_BS3);
    } else {
        reg_write32(&GPIOE->BSRR, GPIO_BSRR_BR3);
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
    if ((start % (uintptr_t)BOARD_DMA_ALIGNMENT) != 0U) {
        return false; /* H743 DMA buffers must be 32-byte aligned (cache line) */
    }
    bool in_d2 = (start >= (uintptr_t)BOARD_DMA_RAM_BASE) && (end <= (uintptr_t)BOARD_DMA_RAM_END);
    bool in_axi =
        (start >= (uintptr_t)BOARD_AXI_SRAM_BASE) && (end <= (uintptr_t)BOARD_AXI_SRAM_END);
    return in_d2 || in_axi;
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
    h7_gpio_af(1U, 6U, 4U, true, 1U);
    h7_gpio_af(1U, 7U, 4U, true, 1U);
    return released;
}
