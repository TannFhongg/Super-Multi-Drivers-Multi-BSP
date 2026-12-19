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
#include <stddef.h>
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
 * Register offsets are computed with offsetof() on the CMSIS RCC_TypeDef and bit
 * positions come from the CMSIS RCC_*_Pos macros, so a CMSIS header update that
 * moves a register or a bit fails to compile here instead of silently drifting.
 * RCC_DESC_OFF_NONE marks a register that does not exist for the instance. */
#define RCC_DESC_OFF_NONE 0xFFFFU

typedef struct {
    uint16_t enr_off;  /* offsetof(RCC_TypeDef, xxxENR) from RCC_BASE */
    uint16_t rstr_off; /* offsetof(RCC_TypeDef, xxxRSTR), or RCC_DESC_OFF_NONE */
    uint8_t en_bit;    /* RCC_xxxEN_Pos bit position in the enable register */
    uint8_t rst_bit;   /* RCC_xxxRST_Pos bit position in the reset register */
} rcc_periph_desc_t;

#define RCC_DESC_NONE \
    { RCC_DESC_OFF_NONE, RCC_DESC_OFF_NONE, 0U, 0U }

#define RCC_OFF(type, field) ((uint16_t)offsetof(type, field))

/* Compile-time check: the register named by `field` must be 32-bit aligned and
 * its offset must fit the uint16_t descriptor.  Any CMSIS layout change that
 * breaks this fails at build time. */
#define RCC_FIELD_ASSERT(field) \
    _Static_assert((offsetof(RCC_TypeDef, field) % 4U) == 0U, \
                   "RCC_" #field " offset is not 32-bit aligned"); \
    _Static_assert(offsetof(RCC_TypeDef, field) <= (size_t)RCC_DESC_OFF_NONE, \
                   "RCC_" #field " offset does not fit rcc_periph_desc_t")

#if defined(MDRV_FAMILY_F1) && MDRV_FAMILY_F1
RCC_FIELD_ASSERT(APB1ENR);
RCC_FIELD_ASSERT(APB2ENR);
RCC_FIELD_ASSERT(AHBENR);
RCC_FIELD_ASSERT(APB1RSTR);
RCC_FIELD_ASSERT(APB2RSTR);
#elif defined(MDRV_FAMILY_F4) && MDRV_FAMILY_F4
RCC_FIELD_ASSERT(AHB1ENR);
RCC_FIELD_ASSERT(APB1ENR);
RCC_FIELD_ASSERT(APB2ENR);
RCC_FIELD_ASSERT(AHB1RSTR);
RCC_FIELD_ASSERT(APB1RSTR);
RCC_FIELD_ASSERT(APB2RSTR);
#elif defined(MDRV_FAMILY_H7) && MDRV_FAMILY_H7
RCC_FIELD_ASSERT(AHB1ENR);
RCC_FIELD_ASSERT(AHB4ENR);
RCC_FIELD_ASSERT(APB1LENR);
RCC_FIELD_ASSERT(APB1HENR);
RCC_FIELD_ASSERT(APB2ENR);
RCC_FIELD_ASSERT(APB4ENR);
RCC_FIELD_ASSERT(AHB1RSTR);
RCC_FIELD_ASSERT(AHB4RSTR);
RCC_FIELD_ASSERT(APB1LRSTR);
RCC_FIELD_ASSERT(APB1HRSTR);
RCC_FIELD_ASSERT(APB2RSTR);
RCC_FIELD_ASSERT(APB4RSTR);
#else
#error "mdrv: define exactly one of MDRV_FAMILY_F1, MDRV_FAMILY_F4, MDRV_FAMILY_H7 to 1"
#endif

/* Per-family table generated from the CMSIS headers:
 *   offset  = offsetof(RCC_TypeDef, field)
 *   en_bit  = RCC_<reg>_<periph>EN_Pos
 *   rst_bit = RCC_<reg>_<periph>RST_Pos
 * Instances that do not exist on the family are RCC_DESC_NONE (return false). */
#if defined(MDRV_FAMILY_F1) && MDRV_FAMILY_F1
static const rcc_periph_desc_t rcc_periph_table[RCC_PERIPH_COUNT] = {
    [RCC_PERIPH_I2C1] = {RCC_OFF(RCC_TypeDef, APB1ENR), RCC_OFF(RCC_TypeDef, APB1RSTR), (uint8_t)RCC_APB1ENR_I2C1EN_Pos, (uint8_t)RCC_APB1RSTR_I2C1RST_Pos},
    [RCC_PERIPH_I2C2] = {RCC_OFF(RCC_TypeDef, APB1ENR), RCC_OFF(RCC_TypeDef, APB1RSTR), (uint8_t)RCC_APB1ENR_I2C2EN_Pos, (uint8_t)RCC_APB1RSTR_I2C2RST_Pos},
    [RCC_PERIPH_I2C3] = RCC_DESC_NONE,
    [RCC_PERIPH_I2C4] = RCC_DESC_NONE,
    [RCC_PERIPH_SPI1] = {RCC_OFF(RCC_TypeDef, APB2ENR), RCC_OFF(RCC_TypeDef, APB2RSTR), (uint8_t)RCC_APB2ENR_SPI1EN_Pos, (uint8_t)RCC_APB2RSTR_SPI1RST_Pos},
    [RCC_PERIPH_SPI2] = {RCC_OFF(RCC_TypeDef, APB1ENR), RCC_OFF(RCC_TypeDef, APB1RSTR), (uint8_t)RCC_APB1ENR_SPI2EN_Pos, (uint8_t)RCC_APB1RSTR_SPI2RST_Pos},
    [RCC_PERIPH_SPI3] = RCC_DESC_NONE,
    [RCC_PERIPH_SPI4] = RCC_DESC_NONE,
    [RCC_PERIPH_SPI5] = RCC_DESC_NONE,
    [RCC_PERIPH_SPI6] = RCC_DESC_NONE,
    [RCC_PERIPH_USART1] = {RCC_OFF(RCC_TypeDef, APB2ENR), RCC_OFF(RCC_TypeDef, APB2RSTR), (uint8_t)RCC_APB2ENR_USART1EN_Pos, (uint8_t)RCC_APB2RSTR_USART1RST_Pos},
    [RCC_PERIPH_USART2] = {RCC_OFF(RCC_TypeDef, APB1ENR), RCC_OFF(RCC_TypeDef, APB1RSTR), (uint8_t)RCC_APB1ENR_USART2EN_Pos, (uint8_t)RCC_APB1RSTR_USART2RST_Pos},
    [RCC_PERIPH_USART3] = {RCC_OFF(RCC_TypeDef, APB1ENR), RCC_OFF(RCC_TypeDef, APB1RSTR), (uint8_t)RCC_APB1ENR_USART3EN_Pos, (uint8_t)RCC_APB1RSTR_USART3RST_Pos},
    [RCC_PERIPH_UART4] = RCC_DESC_NONE,
    [RCC_PERIPH_UART5] = RCC_DESC_NONE,
    [RCC_PERIPH_USART6] = RCC_DESC_NONE,
    [RCC_PERIPH_UART7] = RCC_DESC_NONE,
    [RCC_PERIPH_UART8] = RCC_DESC_NONE,
    [RCC_PERIPH_DMA1] = {RCC_OFF(RCC_TypeDef, AHBENR), RCC_DESC_OFF_NONE, (uint8_t)RCC_AHBENR_DMA1EN_Pos, 0U},
    [RCC_PERIPH_DMA2] = RCC_DESC_NONE,
    [RCC_PERIPH_BDMA] = RCC_DESC_NONE,
    [RCC_PERIPH_CAN1] = {RCC_OFF(RCC_TypeDef, APB1ENR), RCC_OFF(RCC_TypeDef, APB1RSTR), (uint8_t)RCC_APB1ENR_CAN1EN_Pos, (uint8_t)RCC_APB1RSTR_CAN1RST_Pos},
    [RCC_PERIPH_FDCAN] = RCC_DESC_NONE,
    [RCC_PERIPH_GPIOA] = {RCC_OFF(RCC_TypeDef, APB2ENR), RCC_OFF(RCC_TypeDef, APB2RSTR), (uint8_t)RCC_APB2ENR_IOPAEN_Pos, (uint8_t)RCC_APB2RSTR_IOPARST_Pos},
    [RCC_PERIPH_GPIOB] = {RCC_OFF(RCC_TypeDef, APB2ENR), RCC_OFF(RCC_TypeDef, APB2RSTR), (uint8_t)RCC_APB2ENR_IOPBEN_Pos, (uint8_t)RCC_APB2RSTR_IOPBRST_Pos},
    [RCC_PERIPH_GPIOC] = {RCC_OFF(RCC_TypeDef, APB2ENR), RCC_OFF(RCC_TypeDef, APB2RSTR), (uint8_t)RCC_APB2ENR_IOPCEN_Pos, (uint8_t)RCC_APB2RSTR_IOPCRST_Pos},
    [RCC_PERIPH_GPIOD] = {RCC_OFF(RCC_TypeDef, APB2ENR), RCC_OFF(RCC_TypeDef, APB2RSTR), (uint8_t)RCC_APB2ENR_IOPDEN_Pos, (uint8_t)RCC_APB2RSTR_IOPDRST_Pos},
    [RCC_PERIPH_GPIOE] = {RCC_OFF(RCC_TypeDef, APB2ENR), RCC_OFF(RCC_TypeDef, APB2RSTR), (uint8_t)RCC_APB2ENR_IOPEEN_Pos, (uint8_t)RCC_APB2RSTR_IOPERST_Pos},
    [RCC_PERIPH_GPIOF] = RCC_DESC_NONE,
    [RCC_PERIPH_GPIOG] = RCC_DESC_NONE,
    [RCC_PERIPH_GPIOH] = RCC_DESC_NONE,
    [RCC_PERIPH_GPIOI] = RCC_DESC_NONE,
    [RCC_PERIPH_GPIOJ] = RCC_DESC_NONE,
    [RCC_PERIPH_GPIOK] = RCC_DESC_NONE,
    [RCC_PERIPH_AFIO] = {RCC_OFF(RCC_TypeDef, APB2ENR), RCC_OFF(RCC_TypeDef, APB2RSTR), (uint8_t)RCC_APB2ENR_AFIOEN_Pos, (uint8_t)RCC_APB2RSTR_AFIORST_Pos},
    [RCC_PERIPH_SYSCFG] = RCC_DESC_NONE,
};

#elif defined(MDRV_FAMILY_F4) && MDRV_FAMILY_F4
static const rcc_periph_desc_t rcc_periph_table[RCC_PERIPH_COUNT] = {
    [RCC_PERIPH_I2C1] = {RCC_OFF(RCC_TypeDef, APB1ENR), RCC_OFF(RCC_TypeDef, APB1RSTR), (uint8_t)RCC_APB1ENR_I2C1EN_Pos, (uint8_t)RCC_APB1RSTR_I2C1RST_Pos},
    [RCC_PERIPH_I2C2] = {RCC_OFF(RCC_TypeDef, APB1ENR), RCC_OFF(RCC_TypeDef, APB1RSTR), (uint8_t)RCC_APB1ENR_I2C2EN_Pos, (uint8_t)RCC_APB1RSTR_I2C2RST_Pos},
    [RCC_PERIPH_I2C3] = {RCC_OFF(RCC_TypeDef, APB1ENR), RCC_OFF(RCC_TypeDef, APB1RSTR), (uint8_t)RCC_APB1ENR_I2C3EN_Pos, (uint8_t)RCC_APB1RSTR_I2C3RST_Pos},
    [RCC_PERIPH_I2C4] = RCC_DESC_NONE,
    [RCC_PERIPH_SPI1] = {RCC_OFF(RCC_TypeDef, APB2ENR), RCC_OFF(RCC_TypeDef, APB2RSTR), (uint8_t)RCC_APB2ENR_SPI1EN_Pos, (uint8_t)RCC_APB2RSTR_SPI1RST_Pos},
    [RCC_PERIPH_SPI2] = {RCC_OFF(RCC_TypeDef, APB1ENR), RCC_OFF(RCC_TypeDef, APB1RSTR), (uint8_t)RCC_APB1ENR_SPI2EN_Pos, (uint8_t)RCC_APB1RSTR_SPI2RST_Pos},
    [RCC_PERIPH_SPI3] = {RCC_OFF(RCC_TypeDef, APB1ENR), RCC_OFF(RCC_TypeDef, APB1RSTR), (uint8_t)RCC_APB1ENR_SPI3EN_Pos, (uint8_t)RCC_APB1RSTR_SPI3RST_Pos},
    [RCC_PERIPH_SPI4] = {RCC_OFF(RCC_TypeDef, APB2ENR), RCC_OFF(RCC_TypeDef, APB2RSTR), (uint8_t)RCC_APB2ENR_SPI4EN_Pos, (uint8_t)RCC_APB2RSTR_SPI4RST_Pos},
    [RCC_PERIPH_SPI5] = {RCC_OFF(RCC_TypeDef, APB2ENR), RCC_OFF(RCC_TypeDef, APB2RSTR), (uint8_t)RCC_APB2ENR_SPI5EN_Pos, (uint8_t)RCC_APB2RSTR_SPI5RST_Pos},
    [RCC_PERIPH_SPI6] = RCC_DESC_NONE,
    [RCC_PERIPH_USART1] = {RCC_OFF(RCC_TypeDef, APB2ENR), RCC_OFF(RCC_TypeDef, APB2RSTR), (uint8_t)RCC_APB2ENR_USART1EN_Pos, (uint8_t)RCC_APB2RSTR_USART1RST_Pos},
    [RCC_PERIPH_USART2] = {RCC_OFF(RCC_TypeDef, APB1ENR), RCC_OFF(RCC_TypeDef, APB1RSTR), (uint8_t)RCC_APB1ENR_USART2EN_Pos, (uint8_t)RCC_APB1RSTR_USART2RST_Pos},
    [RCC_PERIPH_USART3] = RCC_DESC_NONE,
    [RCC_PERIPH_UART4] = RCC_DESC_NONE,
    [RCC_PERIPH_UART5] = RCC_DESC_NONE,
    [RCC_PERIPH_USART6] = {RCC_OFF(RCC_TypeDef, APB2ENR), RCC_OFF(RCC_TypeDef, APB2RSTR), (uint8_t)RCC_APB2ENR_USART6EN_Pos, (uint8_t)RCC_APB2RSTR_USART6RST_Pos},
    [RCC_PERIPH_UART7] = RCC_DESC_NONE,
    [RCC_PERIPH_UART8] = RCC_DESC_NONE,
    [RCC_PERIPH_DMA1] = {RCC_OFF(RCC_TypeDef, AHB1ENR), RCC_OFF(RCC_TypeDef, AHB1RSTR), (uint8_t)RCC_AHB1ENR_DMA1EN_Pos, (uint8_t)RCC_AHB1RSTR_DMA1RST_Pos},
    [RCC_PERIPH_DMA2] = {RCC_OFF(RCC_TypeDef, AHB1ENR), RCC_OFF(RCC_TypeDef, AHB1RSTR), (uint8_t)RCC_AHB1ENR_DMA2EN_Pos, (uint8_t)RCC_AHB1RSTR_DMA2RST_Pos},
    [RCC_PERIPH_BDMA] = RCC_DESC_NONE,
    [RCC_PERIPH_CAN1] = RCC_DESC_NONE,
    [RCC_PERIPH_FDCAN] = RCC_DESC_NONE,
    [RCC_PERIPH_GPIOA] = {RCC_OFF(RCC_TypeDef, AHB1ENR), RCC_OFF(RCC_TypeDef, AHB1RSTR), (uint8_t)RCC_AHB1ENR_GPIOAEN_Pos, (uint8_t)RCC_AHB1RSTR_GPIOARST_Pos},
    [RCC_PERIPH_GPIOB] = {RCC_OFF(RCC_TypeDef, AHB1ENR), RCC_OFF(RCC_TypeDef, AHB1RSTR), (uint8_t)RCC_AHB1ENR_GPIOBEN_Pos, (uint8_t)RCC_AHB1RSTR_GPIOBRST_Pos},
    [RCC_PERIPH_GPIOC] = {RCC_OFF(RCC_TypeDef, AHB1ENR), RCC_OFF(RCC_TypeDef, AHB1RSTR), (uint8_t)RCC_AHB1ENR_GPIOCEN_Pos, (uint8_t)RCC_AHB1RSTR_GPIOCRST_Pos},
    [RCC_PERIPH_GPIOD] = {RCC_OFF(RCC_TypeDef, AHB1ENR), RCC_OFF(RCC_TypeDef, AHB1RSTR), (uint8_t)RCC_AHB1ENR_GPIODEN_Pos, (uint8_t)RCC_AHB1RSTR_GPIODRST_Pos},
    [RCC_PERIPH_GPIOE] = {RCC_OFF(RCC_TypeDef, AHB1ENR), RCC_OFF(RCC_TypeDef, AHB1RSTR), (uint8_t)RCC_AHB1ENR_GPIOEEN_Pos, (uint8_t)RCC_AHB1RSTR_GPIOERST_Pos},
    [RCC_PERIPH_GPIOF] = RCC_DESC_NONE,
    [RCC_PERIPH_GPIOG] = RCC_DESC_NONE,
    [RCC_PERIPH_GPIOH] = {RCC_OFF(RCC_TypeDef, AHB1ENR), RCC_OFF(RCC_TypeDef, AHB1RSTR), (uint8_t)RCC_AHB1ENR_GPIOHEN_Pos, (uint8_t)RCC_AHB1RSTR_GPIOHRST_Pos},
    [RCC_PERIPH_GPIOI] = RCC_DESC_NONE,
    [RCC_PERIPH_GPIOJ] = RCC_DESC_NONE,
    [RCC_PERIPH_GPIOK] = RCC_DESC_NONE,
    [RCC_PERIPH_AFIO] = RCC_DESC_NONE,
    [RCC_PERIPH_SYSCFG] = {RCC_OFF(RCC_TypeDef, APB2ENR), RCC_OFF(RCC_TypeDef, APB2RSTR), (uint8_t)RCC_APB2ENR_SYSCFGEN_Pos, (uint8_t)RCC_APB2RSTR_SYSCFGRST_Pos},
};

#elif defined(MDRV_FAMILY_H7) && MDRV_FAMILY_H7
static const rcc_periph_desc_t rcc_periph_table[RCC_PERIPH_COUNT] = {
    [RCC_PERIPH_I2C1] = {RCC_OFF(RCC_TypeDef, APB1LENR), RCC_OFF(RCC_TypeDef, APB1LRSTR), (uint8_t)RCC_APB1LENR_I2C1EN_Pos, (uint8_t)RCC_APB1LRSTR_I2C1RST_Pos},
    [RCC_PERIPH_I2C2] = {RCC_OFF(RCC_TypeDef, APB1LENR), RCC_OFF(RCC_TypeDef, APB1LRSTR), (uint8_t)RCC_APB1LENR_I2C2EN_Pos, (uint8_t)RCC_APB1LRSTR_I2C2RST_Pos},
    [RCC_PERIPH_I2C3] = {RCC_OFF(RCC_TypeDef, APB1LENR), RCC_OFF(RCC_TypeDef, APB1LRSTR), (uint8_t)RCC_APB1LENR_I2C3EN_Pos, (uint8_t)RCC_APB1LRSTR_I2C3RST_Pos},
    [RCC_PERIPH_I2C4] = {RCC_OFF(RCC_TypeDef, APB4ENR), RCC_OFF(RCC_TypeDef, APB4RSTR), (uint8_t)RCC_APB4ENR_I2C4EN_Pos, (uint8_t)RCC_APB4RSTR_I2C4RST_Pos},
    [RCC_PERIPH_SPI1] = {RCC_OFF(RCC_TypeDef, APB2ENR), RCC_OFF(RCC_TypeDef, APB2RSTR), (uint8_t)RCC_APB2ENR_SPI1EN_Pos, (uint8_t)RCC_APB2RSTR_SPI1RST_Pos},
    [RCC_PERIPH_SPI2] = {RCC_OFF(RCC_TypeDef, APB1LENR), RCC_OFF(RCC_TypeDef, APB1LRSTR), (uint8_t)RCC_APB1LENR_SPI2EN_Pos, (uint8_t)RCC_APB1LRSTR_SPI2RST_Pos},
    [RCC_PERIPH_SPI3] = {RCC_OFF(RCC_TypeDef, APB1LENR), RCC_OFF(RCC_TypeDef, APB1LRSTR), (uint8_t)RCC_APB1LENR_SPI3EN_Pos, (uint8_t)RCC_APB1LRSTR_SPI3RST_Pos},
    [RCC_PERIPH_SPI4] = {RCC_OFF(RCC_TypeDef, APB2ENR), RCC_OFF(RCC_TypeDef, APB2RSTR), (uint8_t)RCC_APB2ENR_SPI4EN_Pos, (uint8_t)RCC_APB2RSTR_SPI4RST_Pos},
    [RCC_PERIPH_SPI5] = {RCC_OFF(RCC_TypeDef, APB2ENR), RCC_OFF(RCC_TypeDef, APB2RSTR), (uint8_t)RCC_APB2ENR_SPI5EN_Pos, (uint8_t)RCC_APB2RSTR_SPI5RST_Pos},
    [RCC_PERIPH_SPI6] = {RCC_OFF(RCC_TypeDef, APB4ENR), RCC_OFF(RCC_TypeDef, APB4RSTR), (uint8_t)RCC_APB4ENR_SPI6EN_Pos, (uint8_t)RCC_APB4RSTR_SPI6RST_Pos},
    [RCC_PERIPH_USART1] = {RCC_OFF(RCC_TypeDef, APB2ENR), RCC_OFF(RCC_TypeDef, APB2RSTR), (uint8_t)RCC_APB2ENR_USART1EN_Pos, (uint8_t)RCC_APB2RSTR_USART1RST_Pos},
    [RCC_PERIPH_USART2] = {RCC_OFF(RCC_TypeDef, APB1LENR), RCC_OFF(RCC_TypeDef, APB1LRSTR), (uint8_t)RCC_APB1LENR_USART2EN_Pos, (uint8_t)RCC_APB1LRSTR_USART2RST_Pos},
    [RCC_PERIPH_USART3] = {RCC_OFF(RCC_TypeDef, APB1LENR), RCC_OFF(RCC_TypeDef, APB1LRSTR), (uint8_t)RCC_APB1LENR_USART3EN_Pos, (uint8_t)RCC_APB1LRSTR_USART3RST_Pos},
    [RCC_PERIPH_UART4] = {RCC_OFF(RCC_TypeDef, APB1LENR), RCC_OFF(RCC_TypeDef, APB1LRSTR), (uint8_t)RCC_APB1LENR_UART4EN_Pos, (uint8_t)RCC_APB1LRSTR_UART4RST_Pos},
    [RCC_PERIPH_UART5] = {RCC_OFF(RCC_TypeDef, APB1LENR), RCC_OFF(RCC_TypeDef, APB1LRSTR), (uint8_t)RCC_APB1LENR_UART5EN_Pos, (uint8_t)RCC_APB1LRSTR_UART5RST_Pos},
    [RCC_PERIPH_USART6] = {RCC_OFF(RCC_TypeDef, APB2ENR), RCC_OFF(RCC_TypeDef, APB2RSTR), (uint8_t)RCC_APB2ENR_USART6EN_Pos, (uint8_t)RCC_APB2RSTR_USART6RST_Pos},
    [RCC_PERIPH_UART7] = {RCC_OFF(RCC_TypeDef, APB1LENR), RCC_OFF(RCC_TypeDef, APB1LRSTR), (uint8_t)RCC_APB1LENR_UART7EN_Pos, (uint8_t)RCC_APB1LRSTR_UART7RST_Pos},
    [RCC_PERIPH_UART8] = {RCC_OFF(RCC_TypeDef, APB1LENR), RCC_OFF(RCC_TypeDef, APB1LRSTR), (uint8_t)RCC_APB1LENR_UART8EN_Pos, (uint8_t)RCC_APB1LRSTR_UART8RST_Pos},
    [RCC_PERIPH_DMA1] = {RCC_OFF(RCC_TypeDef, AHB1ENR), RCC_OFF(RCC_TypeDef, AHB1RSTR), (uint8_t)RCC_AHB1ENR_DMA1EN_Pos, (uint8_t)RCC_AHB1RSTR_DMA1RST_Pos},
    [RCC_PERIPH_DMA2] = {RCC_OFF(RCC_TypeDef, AHB1ENR), RCC_OFF(RCC_TypeDef, AHB1RSTR), (uint8_t)RCC_AHB1ENR_DMA2EN_Pos, (uint8_t)RCC_AHB1RSTR_DMA2RST_Pos},
    [RCC_PERIPH_BDMA] = {RCC_OFF(RCC_TypeDef, AHB4ENR), RCC_OFF(RCC_TypeDef, AHB4RSTR), (uint8_t)RCC_AHB4ENR_BDMAEN_Pos, (uint8_t)RCC_AHB4RSTR_BDMARST_Pos},
    [RCC_PERIPH_CAN1] = RCC_DESC_NONE,
    [RCC_PERIPH_FDCAN] = {RCC_OFF(RCC_TypeDef, APB1HENR), RCC_OFF(RCC_TypeDef, APB1HRSTR), (uint8_t)RCC_APB1HENR_FDCANEN_Pos, (uint8_t)RCC_APB1HRSTR_FDCANRST_Pos},
    [RCC_PERIPH_GPIOA] = {RCC_OFF(RCC_TypeDef, AHB4ENR), RCC_OFF(RCC_TypeDef, AHB4RSTR), (uint8_t)RCC_AHB4ENR_GPIOAEN_Pos, (uint8_t)RCC_AHB4RSTR_GPIOARST_Pos},
    [RCC_PERIPH_GPIOB] = {RCC_OFF(RCC_TypeDef, AHB4ENR), RCC_OFF(RCC_TypeDef, AHB4RSTR), (uint8_t)RCC_AHB4ENR_GPIOBEN_Pos, (uint8_t)RCC_AHB4RSTR_GPIOBRST_Pos},
    [RCC_PERIPH_GPIOC] = {RCC_OFF(RCC_TypeDef, AHB4ENR), RCC_OFF(RCC_TypeDef, AHB4RSTR), (uint8_t)RCC_AHB4ENR_GPIOCEN_Pos, (uint8_t)RCC_AHB4RSTR_GPIOCRST_Pos},
    [RCC_PERIPH_GPIOD] = {RCC_OFF(RCC_TypeDef, AHB4ENR), RCC_OFF(RCC_TypeDef, AHB4RSTR), (uint8_t)RCC_AHB4ENR_GPIODEN_Pos, (uint8_t)RCC_AHB4RSTR_GPIODRST_Pos},
    [RCC_PERIPH_GPIOE] = {RCC_OFF(RCC_TypeDef, AHB4ENR), RCC_OFF(RCC_TypeDef, AHB4RSTR), (uint8_t)RCC_AHB4ENR_GPIOEEN_Pos, (uint8_t)RCC_AHB4RSTR_GPIOERST_Pos},
    [RCC_PERIPH_GPIOF] = {RCC_OFF(RCC_TypeDef, AHB4ENR), RCC_OFF(RCC_TypeDef, AHB4RSTR), (uint8_t)RCC_AHB4ENR_GPIOFEN_Pos, (uint8_t)RCC_AHB4RSTR_GPIOFRST_Pos},
    [RCC_PERIPH_GPIOG] = {RCC_OFF(RCC_TypeDef, AHB4ENR), RCC_OFF(RCC_TypeDef, AHB4RSTR), (uint8_t)RCC_AHB4ENR_GPIOGEN_Pos, (uint8_t)RCC_AHB4RSTR_GPIOGRST_Pos},
    [RCC_PERIPH_GPIOH] = {RCC_OFF(RCC_TypeDef, AHB4ENR), RCC_OFF(RCC_TypeDef, AHB4RSTR), (uint8_t)RCC_AHB4ENR_GPIOHEN_Pos, (uint8_t)RCC_AHB4RSTR_GPIOHRST_Pos},
    [RCC_PERIPH_GPIOI] = {RCC_OFF(RCC_TypeDef, AHB4ENR), RCC_OFF(RCC_TypeDef, AHB4RSTR), (uint8_t)RCC_AHB4ENR_GPIOIEN_Pos, (uint8_t)RCC_AHB4RSTR_GPIOIRST_Pos},
    [RCC_PERIPH_GPIOJ] = {RCC_OFF(RCC_TypeDef, AHB4ENR), RCC_OFF(RCC_TypeDef, AHB4RSTR), (uint8_t)RCC_AHB4ENR_GPIOJEN_Pos, (uint8_t)RCC_AHB4RSTR_GPIOJRST_Pos},
    [RCC_PERIPH_GPIOK] = {RCC_OFF(RCC_TypeDef, AHB4ENR), RCC_OFF(RCC_TypeDef, AHB4RSTR), (uint8_t)RCC_AHB4ENR_GPIOKEN_Pos, (uint8_t)RCC_AHB4RSTR_GPIOKRST_Pos},
    [RCC_PERIPH_AFIO] = RCC_DESC_NONE,
    [RCC_PERIPH_SYSCFG] = {RCC_OFF(RCC_TypeDef, APB4ENR), RCC_OFF(RCC_TypeDef, APB4RSTR), (uint8_t)RCC_APB4ENR_SYSCFGEN_Pos, (uint8_t)RCC_APB4RSTR_SYSCFGRST_Pos},
};


#else
#error "mdrv: define exactly one of MDRV_FAMILY_F1, MDRV_FAMILY_F4, MDRV_FAMILY_H7 to 1"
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
