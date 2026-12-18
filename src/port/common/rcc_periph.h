/* rcc_periph.h — peripheral bus-clock enable / disable / reset-pulse helpers.
 *
 * Covers the bus-interface clock of every peripheral used by the drivers and by
 * the BSP (GPIO ports, AFIO/SYSCFG).  Kernel-clock selection on H7 (RCC_CCIPR /
 * D2CCIP1R / D2CCIP2R / D3CCIPR) belongs to the BSP clock tree in boards/<b>/;
 * this header only gates the bus clock enable and reset bits.
 *
 * Register offsets are taken from the CMSIS device headers (RCC_TypeDef layout)
 * and the bit positions from the same headers; behaviour from:
 *  - RM0008 Rev 21 §7.3.4 (RCC_APB2RSTR), §7.3.5 (RCC_APB1RSTR),
 *    §7.3.6 (RCC_AHBENR), §7.3.7 (RCC_APB2ENR), §7.3.8 (RCC_APB1ENR)
 *  - RM0383 Rev 4 §6.3.5 (RCC_AHB1RSTR), §6.3.7 (RCC_APB1RSTR), §6.3.8 (RCC_APB2RSTR),
 *    §6.3.9 (RCC_AHB1ENR), §6.3.11 (RCC_APB1ENR), §6.3.12 (RCC_APB2ENR)
 *  - RM0433 Rev 9 §8.7.29 (RCC_AHB1RSTR), §8.7.31 (RCC_AHB4RSTR), §8.7.33 (RCC_APB1LRSTR),
 *    §8.7.34 (RCC_APB1HRSTR), §8.7.35 (RCC_APB2RSTR), §8.7.36 (RCC_APB4RSTR),
 *    §8.7.41 (RCC_AHB1ENR), §8.7.43 (RCC_AHB4ENR), §8.7.45 (RCC_APB1LENR),
 *    §8.7.46 (RCC_APB1HENR), §8.7.47 (RCC_APB2ENR), §8.7.48 (RCC_APB4ENR)
 *
 * On H7, DMAMUX1 is clocked by the DMA1EN/DMA2EN bits (RM0433 §8.7.41) and
 * DMAMUX2 by BDMAEN (RM0433 §8.7.43); there is no separate DMAMUX enable bit.
 * On F1 there is no AHB reset register, so rcc_periph_reset_pulse() returns 0
 * for DMA1 (no reset bit exists; RM0008 §7.3).
 *
 * All helpers are safe to call from board code and from port backends.  They
 * read back the enable register after setting the bit so the write has reached
 * the RCC block before the caller touches the peripheral (the RMs do not specify
 * a status flag for bus-clock enable; read-back is the strongest portable
 * confirmation without a guessed delay loop).
 */
#ifndef MDRV_PORT_COMMON_RCC_PERIPH_H
#define MDRV_PORT_COMMON_RCC_PERIPH_H

#include <stdbool.h>
#include <stdint.h>

#include "mdrv_cmsis.h"
#include "reg.h"

/* Peripheral identifiers for bus-clock control.  Names follow the instance
 * numbering of the STM32 parts; instances absent on a family are rejected at
 * run time (rcc_periph_* returns false). */
typedef enum {
    RCC_PERIPH_I2C1 = 0,
    RCC_PERIPH_I2C2,
    RCC_PERIPH_I2C3,
    RCC_PERIPH_I2C4,
    RCC_PERIPH_SPI1,
    RCC_PERIPH_SPI2,
    RCC_PERIPH_SPI3,
    RCC_PERIPH_SPI4,
    RCC_PERIPH_SPI5,
    RCC_PERIPH_SPI6,
    RCC_PERIPH_USART1,
    RCC_PERIPH_USART2,
    RCC_PERIPH_USART3,
    RCC_PERIPH_UART4,
    RCC_PERIPH_UART5,
    RCC_PERIPH_USART6,
    RCC_PERIPH_UART7,
    RCC_PERIPH_UART8,
    RCC_PERIPH_DMA1,
    RCC_PERIPH_DMA2,
    RCC_PERIPH_BDMA,
    RCC_PERIPH_CAN1,
    RCC_PERIPH_FDCAN,
    RCC_PERIPH_GPIOA,
    RCC_PERIPH_GPIOB,
    RCC_PERIPH_GPIOC,
    RCC_PERIPH_GPIOD,
    RCC_PERIPH_GPIOE,
    RCC_PERIPH_GPIOF,
    RCC_PERIPH_GPIOG,
    RCC_PERIPH_GPIOH,
    RCC_PERIPH_GPIOI,
    RCC_PERIPH_GPIOJ,
    RCC_PERIPH_GPIOK,
    RCC_PERIPH_AFIO,
    RCC_PERIPH_SYSCFG,
    RCC_PERIPH_COUNT
} rcc_periph_t;

/* Descriptor of the RCC registers controlling one peripheral.
 * RCC_DESC_OFF_NONE marks a register that does not exist for the instance. */
#define RCC_DESC_OFF_NONE 0xFFFFU

typedef struct {
    uint16_t enr_off;  /* RCC_xxxENR offset from RCC_BASE */
    uint16_t rstr_off; /* RCC_xxxRSTR offset from RCC_BASE, or RCC_DESC_OFF_NONE */
    uint8_t en_bit;    /* bit position inside the enable register */
    uint8_t rst_bit;   /* bit position inside the reset register */
} rcc_periph_desc_t;

#define RCC_DESC_NONE \
    { RCC_DESC_OFF_NONE, RCC_DESC_OFF_NONE, 0U, 0U }

#if defined(MDRV_FAMILY_F1) && MDRV_FAMILY_F1

#define RCC_DESC_APB2RSTR_OFF 0x0CU
#define RCC_DESC_APB1RSTR_OFF 0x10U
#define RCC_DESC_AHBENR_OFF 0x14U
#define RCC_DESC_APB2ENR_OFF 0x18U
#define RCC_DESC_APB1ENR_OFF 0x1CU

static const rcc_periph_desc_t rcc_periph_table[RCC_PERIPH_COUNT] = {
    [RCC_PERIPH_I2C1] = {RCC_DESC_APB1ENR_OFF, RCC_DESC_APB1RSTR_OFF, 21U, 21U},
    [RCC_PERIPH_I2C2] = {RCC_DESC_APB1ENR_OFF, RCC_DESC_APB1RSTR_OFF, 22U, 22U},
    [RCC_PERIPH_SPI1] = {RCC_DESC_APB2ENR_OFF, RCC_DESC_APB2RSTR_OFF, 12U, 12U},
    [RCC_PERIPH_SPI2] = {RCC_DESC_APB1ENR_OFF, RCC_DESC_APB1RSTR_OFF, 14U, 14U},
    [RCC_PERIPH_USART1] = {RCC_DESC_APB2ENR_OFF, RCC_DESC_APB2RSTR_OFF, 14U, 14U},
    [RCC_PERIPH_USART2] = {RCC_DESC_APB1ENR_OFF, RCC_DESC_APB1RSTR_OFF, 17U, 17U},
    [RCC_PERIPH_USART3] = {RCC_DESC_APB1ENR_OFF, RCC_DESC_APB1RSTR_OFF, 18U, 18U},
    [RCC_PERIPH_DMA1] = {RCC_DESC_AHBENR_OFF, RCC_DESC_OFF_NONE, 0U, 0U},
    [RCC_PERIPH_CAN1] = {RCC_DESC_APB1ENR_OFF, RCC_DESC_APB1RSTR_OFF, 25U, 25U},
    [RCC_PERIPH_GPIOA] = {RCC_DESC_APB2ENR_OFF, RCC_DESC_APB2RSTR_OFF, 2U, 2U},
    [RCC_PERIPH_GPIOB] = {RCC_DESC_APB2ENR_OFF, RCC_DESC_APB2RSTR_OFF, 3U, 3U},
    [RCC_PERIPH_GPIOC] = {RCC_DESC_APB2ENR_OFF, RCC_DESC_APB2RSTR_OFF, 4U, 4U},
    [RCC_PERIPH_GPIOD] = {RCC_DESC_APB2ENR_OFF, RCC_DESC_APB2RSTR_OFF, 5U, 5U},
    [RCC_PERIPH_GPIOE] = {RCC_DESC_APB2ENR_OFF, RCC_DESC_APB2RSTR_OFF, 6U, 6U},
    [RCC_PERIPH_AFIO] = {RCC_DESC_APB2ENR_OFF, RCC_DESC_APB2RSTR_OFF, 0U, 0U},
    [RCC_PERIPH_I2C3] = RCC_DESC_NONE,
    [RCC_PERIPH_I2C4] = RCC_DESC_NONE,
    [RCC_PERIPH_SPI3] = RCC_DESC_NONE,
    [RCC_PERIPH_SPI4] = RCC_DESC_NONE,
    [RCC_PERIPH_SPI5] = RCC_DESC_NONE,
    [RCC_PERIPH_SPI6] = RCC_DESC_NONE,
    [RCC_PERIPH_UART4] = RCC_DESC_NONE,
    [RCC_PERIPH_UART5] = RCC_DESC_NONE,
    [RCC_PERIPH_USART6] = RCC_DESC_NONE,
    [RCC_PERIPH_UART7] = RCC_DESC_NONE,
    [RCC_PERIPH_UART8] = RCC_DESC_NONE,
    [RCC_PERIPH_DMA2] = RCC_DESC_NONE,
    [RCC_PERIPH_BDMA] = RCC_DESC_NONE,
    [RCC_PERIPH_FDCAN] = RCC_DESC_NONE,
    [RCC_PERIPH_GPIOF] = RCC_DESC_NONE,
    [RCC_PERIPH_GPIOG] = RCC_DESC_NONE,
    [RCC_PERIPH_GPIOH] = RCC_DESC_NONE,
    [RCC_PERIPH_GPIOI] = RCC_DESC_NONE,
    [RCC_PERIPH_GPIOJ] = RCC_DESC_NONE,
    [RCC_PERIPH_GPIOK] = RCC_DESC_NONE,
    [RCC_PERIPH_SYSCFG] = RCC_DESC_NONE,
};

#elif defined(MDRV_FAMILY_F4) && MDRV_FAMILY_F4

#define RCC_DESC_AHB1RSTR_OFF 0x10U
#define RCC_DESC_APB1RSTR_OFF 0x20U
#define RCC_DESC_APB2RSTR_OFF 0x24U
#define RCC_DESC_AHB1ENR_OFF 0x30U
#define RCC_DESC_APB1ENR_OFF 0x40U
#define RCC_DESC_APB2ENR_OFF 0x44U

static const rcc_periph_desc_t rcc_periph_table[RCC_PERIPH_COUNT] = {
    [RCC_PERIPH_I2C1] = {RCC_DESC_APB1ENR_OFF, RCC_DESC_APB1RSTR_OFF, 21U, 21U},
    [RCC_PERIPH_I2C2] = {RCC_DESC_APB1ENR_OFF, RCC_DESC_APB1RSTR_OFF, 22U, 22U},
    [RCC_PERIPH_I2C3] = {RCC_DESC_APB1ENR_OFF, RCC_DESC_APB1RSTR_OFF, 23U, 23U},
    [RCC_PERIPH_SPI1] = {RCC_DESC_APB2ENR_OFF, RCC_DESC_APB2RSTR_OFF, 12U, 12U},
    [RCC_PERIPH_SPI2] = {RCC_DESC_APB1ENR_OFF, RCC_DESC_APB1RSTR_OFF, 14U, 14U},
    [RCC_PERIPH_SPI3] = {RCC_DESC_APB1ENR_OFF, RCC_DESC_APB1RSTR_OFF, 15U, 15U},
    [RCC_PERIPH_SPI4] = {RCC_DESC_APB2ENR_OFF, RCC_DESC_APB2RSTR_OFF, 13U, 13U},
    [RCC_PERIPH_SPI5] = {RCC_DESC_APB2ENR_OFF, RCC_DESC_APB2RSTR_OFF, 20U, 20U},
    [RCC_PERIPH_USART1] = {RCC_DESC_APB2ENR_OFF, RCC_DESC_APB2RSTR_OFF, 4U, 4U},
    [RCC_PERIPH_USART2] = {RCC_DESC_APB1ENR_OFF, RCC_DESC_APB1RSTR_OFF, 17U, 17U},
    [RCC_PERIPH_USART6] = {RCC_DESC_APB2ENR_OFF, RCC_DESC_APB2RSTR_OFF, 5U, 5U},
    [RCC_PERIPH_DMA1] = {RCC_DESC_AHB1ENR_OFF, RCC_DESC_AHB1RSTR_OFF, 21U, 21U},
    [RCC_PERIPH_DMA2] = {RCC_DESC_AHB1ENR_OFF, RCC_DESC_AHB1RSTR_OFF, 22U, 22U},
    [RCC_PERIPH_GPIOA] = {RCC_DESC_AHB1ENR_OFF, RCC_DESC_AHB1RSTR_OFF, 0U, 0U},
    [RCC_PERIPH_GPIOB] = {RCC_DESC_AHB1ENR_OFF, RCC_DESC_AHB1RSTR_OFF, 1U, 1U},
    [RCC_PERIPH_GPIOC] = {RCC_DESC_AHB1ENR_OFF, RCC_DESC_AHB1RSTR_OFF, 2U, 2U},
    [RCC_PERIPH_GPIOD] = {RCC_DESC_AHB1ENR_OFF, RCC_DESC_AHB1RSTR_OFF, 3U, 3U},
    [RCC_PERIPH_GPIOE] = {RCC_DESC_AHB1ENR_OFF, RCC_DESC_AHB1RSTR_OFF, 4U, 4U},
    [RCC_PERIPH_GPIOH] = {RCC_DESC_AHB1ENR_OFF, RCC_DESC_AHB1RSTR_OFF, 7U, 7U},
    [RCC_PERIPH_SYSCFG] = {RCC_DESC_APB2ENR_OFF, RCC_DESC_APB2RSTR_OFF, 14U, 14U},
    [RCC_PERIPH_I2C4] = RCC_DESC_NONE,
    [RCC_PERIPH_SPI6] = RCC_DESC_NONE,
    [RCC_PERIPH_USART3] = RCC_DESC_NONE,
    [RCC_PERIPH_UART4] = RCC_DESC_NONE,
    [RCC_PERIPH_UART5] = RCC_DESC_NONE,
    [RCC_PERIPH_UART7] = RCC_DESC_NONE,
    [RCC_PERIPH_UART8] = RCC_DESC_NONE,
    [RCC_PERIPH_BDMA] = RCC_DESC_NONE,
    [RCC_PERIPH_CAN1] = RCC_DESC_NONE,
    [RCC_PERIPH_FDCAN] = RCC_DESC_NONE,
    [RCC_PERIPH_GPIOF] = RCC_DESC_NONE,
    [RCC_PERIPH_GPIOG] = RCC_DESC_NONE,
    [RCC_PERIPH_GPIOI] = RCC_DESC_NONE,
    [RCC_PERIPH_GPIOJ] = RCC_DESC_NONE,
    [RCC_PERIPH_GPIOK] = RCC_DESC_NONE,
    [RCC_PERIPH_AFIO] = RCC_DESC_NONE,
};

#elif defined(MDRV_FAMILY_H7) && MDRV_FAMILY_H7

#define RCC_DESC_AHB1RSTR_OFF 0x80U
#define RCC_DESC_AHB4RSTR_OFF 0x88U
#define RCC_DESC_APB1LRSTR_OFF 0x90U
#define RCC_DESC_APB1HRSTR_OFF 0x94U
#define RCC_DESC_APB2RSTR_OFF 0x98U
#define RCC_DESC_APB4RSTR_OFF 0x9CU
#define RCC_DESC_AHB1ENR_OFF 0xD8U
#define RCC_DESC_AHB4ENR_OFF 0xE0U
#define RCC_DESC_APB1LENR_OFF 0xE8U
#define RCC_DESC_APB1HENR_OFF 0xECU
#define RCC_DESC_APB2ENR_OFF 0xF0U
#define RCC_DESC_APB4ENR_OFF 0xF4U

static const rcc_periph_desc_t rcc_periph_table[RCC_PERIPH_COUNT] = {
    [RCC_PERIPH_I2C1] = {RCC_DESC_APB1LENR_OFF, RCC_DESC_APB1LRSTR_OFF, 21U, 21U},
    [RCC_PERIPH_I2C2] = {RCC_DESC_APB1LENR_OFF, RCC_DESC_APB1LRSTR_OFF, 22U, 22U},
    [RCC_PERIPH_I2C3] = {RCC_DESC_APB1LENR_OFF, RCC_DESC_APB1LRSTR_OFF, 23U, 23U},
    [RCC_PERIPH_I2C4] = {RCC_DESC_APB4ENR_OFF, RCC_DESC_APB4RSTR_OFF, 7U, 7U},
    [RCC_PERIPH_SPI1] = {RCC_DESC_APB2ENR_OFF, RCC_DESC_APB2RSTR_OFF, 12U, 12U},
    [RCC_PERIPH_SPI2] = {RCC_DESC_APB1LENR_OFF, RCC_DESC_APB1LRSTR_OFF, 14U, 14U},
    [RCC_PERIPH_SPI3] = {RCC_DESC_APB1LENR_OFF, RCC_DESC_APB1LRSTR_OFF, 15U, 15U},
    [RCC_PERIPH_SPI4] = {RCC_DESC_APB2ENR_OFF, RCC_DESC_APB2RSTR_OFF, 13U, 13U},
    [RCC_PERIPH_SPI5] = {RCC_DESC_APB2ENR_OFF, RCC_DESC_APB2RSTR_OFF, 20U, 20U},
    [RCC_PERIPH_SPI6] = {RCC_DESC_APB4ENR_OFF, RCC_DESC_APB4RSTR_OFF, 5U, 5U},
    [RCC_PERIPH_USART1] = {RCC_DESC_APB2ENR_OFF, RCC_DESC_APB2RSTR_OFF, 4U, 4U},
    [RCC_PERIPH_USART2] = {RCC_DESC_APB1LENR_OFF, RCC_DESC_APB1LRSTR_OFF, 17U, 17U},
    [RCC_PERIPH_USART3] = {RCC_DESC_APB1LENR_OFF, RCC_DESC_APB1LRSTR_OFF, 18U, 18U},
    [RCC_PERIPH_UART4] = {RCC_DESC_APB1LENR_OFF, RCC_DESC_APB1LRSTR_OFF, 19U, 19U},
    [RCC_PERIPH_UART5] = {RCC_DESC_APB1LENR_OFF, RCC_DESC_APB1LRSTR_OFF, 20U, 20U},
    [RCC_PERIPH_USART6] = {RCC_DESC_APB2ENR_OFF, RCC_DESC_APB2RSTR_OFF, 5U, 5U},
    [RCC_PERIPH_UART7] = {RCC_DESC_APB1LENR_OFF, RCC_DESC_APB1LRSTR_OFF, 30U, 30U},
    [RCC_PERIPH_UART8] = {RCC_DESC_APB1LENR_OFF, RCC_DESC_APB1LRSTR_OFF, 31U, 31U},
    [RCC_PERIPH_DMA1] = {RCC_DESC_AHB1ENR_OFF, RCC_DESC_AHB1RSTR_OFF, 0U, 0U},
    [RCC_PERIPH_DMA2] = {RCC_DESC_AHB1ENR_OFF, RCC_DESC_AHB1RSTR_OFF, 1U, 1U},
    [RCC_PERIPH_BDMA] = {RCC_DESC_AHB4ENR_OFF, RCC_DESC_AHB4RSTR_OFF, 21U, 21U},
    [RCC_PERIPH_FDCAN] = {RCC_DESC_APB1HENR_OFF, RCC_DESC_APB1HRSTR_OFF, 8U, 8U},
    [RCC_PERIPH_GPIOA] = {RCC_DESC_AHB4ENR_OFF, RCC_DESC_AHB4RSTR_OFF, 0U, 0U},
    [RCC_PERIPH_GPIOB] = {RCC_DESC_AHB4ENR_OFF, RCC_DESC_AHB4RSTR_OFF, 1U, 1U},
    [RCC_PERIPH_GPIOC] = {RCC_DESC_AHB4ENR_OFF, RCC_DESC_AHB4RSTR_OFF, 2U, 2U},
    [RCC_PERIPH_GPIOD] = {RCC_DESC_AHB4ENR_OFF, RCC_DESC_AHB4RSTR_OFF, 3U, 3U},
    [RCC_PERIPH_GPIOE] = {RCC_DESC_AHB4ENR_OFF, RCC_DESC_AHB4RSTR_OFF, 4U, 4U},
    [RCC_PERIPH_GPIOF] = {RCC_DESC_AHB4ENR_OFF, RCC_DESC_AHB4RSTR_OFF, 5U, 5U},
    [RCC_PERIPH_GPIOG] = {RCC_DESC_AHB4ENR_OFF, RCC_DESC_AHB4RSTR_OFF, 6U, 6U},
    [RCC_PERIPH_GPIOH] = {RCC_DESC_AHB4ENR_OFF, RCC_DESC_AHB4RSTR_OFF, 7U, 7U},
    [RCC_PERIPH_GPIOI] = {RCC_DESC_AHB4ENR_OFF, RCC_DESC_AHB4RSTR_OFF, 8U, 8U},
    [RCC_PERIPH_GPIOJ] = {RCC_DESC_AHB4ENR_OFF, RCC_DESC_AHB4RSTR_OFF, 9U, 9U},
    [RCC_PERIPH_GPIOK] = {RCC_DESC_AHB4ENR_OFF, RCC_DESC_AHB4RSTR_OFF, 10U, 10U},
    [RCC_PERIPH_SYSCFG] = {RCC_DESC_APB4ENR_OFF, RCC_DESC_APB4RSTR_OFF, 1U, 1U},
    [RCC_PERIPH_CAN1] = RCC_DESC_NONE,
    [RCC_PERIPH_AFIO] = RCC_DESC_NONE,
};

#else
#error "mdrv: define exactly one of MDRV_FAMILY_F1, MDRV_FAMILY_F4, MDRV_FAMILY_H7"
#endif

static inline rcc_periph_desc_t rcc_periph_describe(rcc_periph_t p)
{
    uint32_t idx = (uint32_t)p;
    if (idx >= (uint32_t)RCC_PERIPH_COUNT) {
        rcc_periph_desc_t none = RCC_DESC_NONE;
        return none;
    }
    return rcc_periph_table[idx];
}

static inline volatile uint32_t *rcc_periph_reg(uint16_t offset)
{
    return (volatile uint32_t *)(uintptr_t)((uintptr_t)RCC_BASE + (uintptr_t)offset);
}

/* Enable the bus clock of `p`.  Returns false when `p` has no clock enable bit
 * on the compiled family.  Reads back the enable register after writing. */
static inline bool rcc_periph_enable(rcc_periph_t p)
{
    rcc_periph_desc_t d = rcc_periph_describe(p);
    if (d.enr_off == RCC_DESC_OFF_NONE) {
        return false;
    }
    volatile uint32_t *reg = rcc_periph_reg(d.enr_off);
    reg_set_bits32(reg, (uint32_t)1U << d.en_bit);
    (void)reg_read32(reg);
    return true;
}

/* Disable the bus clock of `p`.  Returns false when `p` is not available. */
static inline bool rcc_periph_disable(rcc_periph_t p)
{
    rcc_periph_desc_t d = rcc_periph_describe(p);
    if (d.enr_off == RCC_DESC_OFF_NONE) {
        return false;
    }
    volatile uint32_t *reg = rcc_periph_reg(d.enr_off);
    reg_clear_bits32(reg, (uint32_t)1U << d.en_bit);
    (void)reg_read32(reg);
    return true;
}

/* Assert then release the peripheral reset of `p` (RCC_xxxRSTR bit).
 * Returns false when the instance has no reset bit on the compiled family
 * (for example DMA1 on F1, where no AHB reset register exists). */
static inline bool rcc_periph_reset_pulse(rcc_periph_t p)
{
    rcc_periph_desc_t d = rcc_periph_describe(p);
    if (d.rstr_off == RCC_DESC_OFF_NONE) {
        return false;
    }
    volatile uint32_t *reg = rcc_periph_reg(d.rstr_off);
    uint32_t mask = (uint32_t)1U << d.rst_bit;
    reg_set_bits32(reg, mask);
    (void)reg_read32(reg);
    reg_clear_bits32(reg, mask);
    (void)reg_read32(reg);
    return true;
}

#endif /* MDRV_PORT_COMMON_RCC_PERIPH_H */
