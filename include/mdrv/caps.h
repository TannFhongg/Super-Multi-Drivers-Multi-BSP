/**
 * @file mdrv/caps.h
 * @brief Per-family capability matrix and peripheral instance identifiers.
 *
 * `mdrv/caps.h` is generated per build family: the build system defines
 * exactly one of `MDRV_FAMILY_F1`, `MDRV_FAMILY_F4` or `MDRV_FAMILY_H7`
 * before including any the mdrv headers. Using an instance identifier that does not
 * exist on the selected family is a compile-time error (the enumerator is not
 * declared). If no family macro is defined, the header falls back to the F1
 * capability set so that headers can be parsed standalone by tooling; real
 * builds always define the family.
 *
 * Capability macros are always defined to 0 or 1 and may be tested with
 * `#if`. Feature checks at runtime return @ref MDRV_ERR_UNSUPPORTED.
 */
#ifndef MDRV_CAPS_H
#define MDRV_CAPS_H

#include "mdrv/compiler.h"

/* ------------------------------------------------------------------------- */
/* Family selection                                                          */
/* ------------------------------------------------------------------------- */
#if defined(MDRV_FAMILY_F1)
#define MDRV_CAPS_FAMILY_F1 1
#elif defined(MDRV_FAMILY_F4)
#define MDRV_CAPS_FAMILY_F4 1
#elif defined(MDRV_FAMILY_H7)
#define MDRV_CAPS_FAMILY_H7 1
#else
#define MDRV_FAMILY_F1 1
#define MDRV_CAPS_FAMILY_F1 1
#define MDRV_CAPS_FAMILY_DEFAULTED 1
#endif

/* ------------------------------------------------------------------------- */
/* Capability macros (always 0 or 1)                                         */
/* ------------------------------------------------------------------------- */
#ifndef MDRV_HAS_I2C
#define MDRV_HAS_I2C 1
#endif
#ifndef MDRV_HAS_SPI
#define MDRV_HAS_SPI 1
#endif
#ifndef MDRV_HAS_UART
#define MDRV_HAS_UART 1
#endif
#ifndef MDRV_HAS_DMA
#define MDRV_HAS_DMA 1
#endif

/* CAN availability: F1 (bxCAN) and H7 (FDCAN) only; F4 parts have no CAN. */
#ifndef MDRV_HAS_CAN
#if defined(MDRV_CAPS_FAMILY_F1)
#define MDRV_HAS_CAN 1
#elif defined(MDRV_CAPS_FAMILY_H7)
#define MDRV_HAS_CAN 1
#else
#define MDRV_HAS_CAN 0
#endif
#endif

/* IP versions (what register model the port implements). */
#if defined(MDRV_CAPS_FAMILY_H7)
#define MDRV_IP_I2C_V1 0
#define MDRV_IP_I2C_V2 1
#define MDRV_IP_SPI_V1 0
#define MDRV_IP_SPI_V2 1
#define MDRV_IP_UART_V1 0
#define MDRV_IP_UART_V2 1
#define MDRV_IP_CAN_BXCAN 0
#define MDRV_IP_CAN_FDCAN 1
#else
#define MDRV_IP_I2C_V1 1
#define MDRV_IP_I2C_V2 0
#define MDRV_IP_SPI_V1 1
#define MDRV_IP_SPI_V2 0
#define MDRV_IP_UART_V1 1
#define MDRV_IP_UART_V2 0
#define MDRV_IP_CAN_BXCAN MDRV_HAS_CAN
#define MDRV_IP_CAN_FDCAN 0
#endif

/* Optional hardware features. */
#if defined(MDRV_CAPS_FAMILY_H7)
#define MDRV_HAS_DMAMUX 1
#define MDRV_HAS_DMA_FIFO 1
#define MDRV_HAS_UART_FIFO 1
#define MDRV_HAS_SPI_FIFO 1
#define MDRV_HAS_I2C_TIMINGR 1
#define MDRV_HAS_DCACHE 1
#define MDRV_HAS_FPU 1
#define MDRV_HAS_MPU 1
#define MDRV_HAS_I2C_FAST_MODE_PLUS 1
#define MDRV_HAS_CAN_FD 0 /* classic CAN only in v0.1 (ADR-0008) */
#elif defined(MDRV_CAPS_FAMILY_F4)
#define MDRV_HAS_DMAMUX 0
#define MDRV_HAS_DMA_FIFO 1
#define MDRV_HAS_UART_FIFO 0
#define MDRV_HAS_SPI_FIFO 0
#define MDRV_HAS_I2C_TIMINGR 0
#define MDRV_HAS_DCACHE 0
#define MDRV_HAS_FPU 1
#define MDRV_HAS_MPU 1
#define MDRV_HAS_I2C_FAST_MODE_PLUS 0
#define MDRV_HAS_CAN_FD 0
#else /* F1 */
#define MDRV_HAS_DMAMUX 0
#define MDRV_HAS_DMA_FIFO 0
#define MDRV_HAS_UART_FIFO 0
#define MDRV_HAS_SPI_FIFO 0
#define MDRV_HAS_I2C_TIMINGR 0
#define MDRV_HAS_DCACHE 0
#define MDRV_HAS_FPU 0
#define MDRV_HAS_MPU 0
#define MDRV_HAS_I2C_FAST_MODE_PLUS 0
#define MDRV_HAS_CAN_FD 0
#endif

/* ------------------------------------------------------------------------- */
/* Instance limits                                                           */
/* ------------------------------------------------------------------------- */
#if defined(MDRV_CAPS_FAMILY_H7)
#define MDRV_UART_MAX_INSTANCES 8U
#define MDRV_SPI_MAX_INSTANCES 6U
#define MDRV_I2C_MAX_INSTANCES 4U
#define MDRV_CAN_MAX_INSTANCES (MDRV_HAS_CAN ? 2U : 0U)
#define MDRV_DMA_MAX_CONTROLLERS 2U
#define MDRV_DMA_CHANNELS_PER_CTRL 8U /* streams */
#elif defined(MDRV_CAPS_FAMILY_F4)
#define MDRV_UART_MAX_INSTANCES 3U
#define MDRV_SPI_MAX_INSTANCES 5U
#define MDRV_I2C_MAX_INSTANCES 3U
#define MDRV_CAN_MAX_INSTANCES 0U
#define MDRV_DMA_MAX_CONTROLLERS 2U
#define MDRV_DMA_CHANNELS_PER_CTRL 8U /* streams */
#else /* F1 */
#define MDRV_UART_MAX_INSTANCES 3U
#define MDRV_SPI_MAX_INSTANCES 2U
#define MDRV_I2C_MAX_INSTANCES 2U
#define MDRV_CAN_MAX_INSTANCES (MDRV_HAS_CAN ? 1U : 0U)
#define MDRV_DMA_MAX_CONTROLLERS 1U
#define MDRV_DMA_CHANNELS_PER_CTRL 7U /* fixed channels */
#endif

/* ------------------------------------------------------------------------- */
/* UART instances                                                            */
/* ------------------------------------------------------------------------- */
typedef enum {
#if defined(MDRV_CAPS_FAMILY_H7)
    MDRV_UART1 = 1,
    MDRV_UART2 = 2,
    MDRV_UART3 = 3,
    MDRV_UART4 = 4,
    MDRV_UART5 = 5,
    MDRV_UART6 = 6,
    MDRV_UART7 = 7,
    MDRV_UART8 = 8
#elif defined(MDRV_CAPS_FAMILY_F4)
    MDRV_UART1 = 1,
    MDRV_UART2 = 2,
    MDRV_UART6 = 6
#else /* F1 */
    MDRV_UART1 = 1,
    MDRV_UART2 = 2,
    MDRV_UART3 = 3
#endif
} mdrv_uart_id_t;

/* ------------------------------------------------------------------------- */
/* SPI instances                                                             */
/* ------------------------------------------------------------------------- */
typedef enum {
#if defined(MDRV_CAPS_FAMILY_H7)
    MDRV_SPI1 = 1,
    MDRV_SPI2 = 2,
    MDRV_SPI3 = 3,
    MDRV_SPI4 = 4,
    MDRV_SPI5 = 5,
    MDRV_SPI6 = 6
#elif defined(MDRV_CAPS_FAMILY_F4)
    MDRV_SPI1 = 1,
    MDRV_SPI2 = 2,
    MDRV_SPI3 = 3,
    MDRV_SPI4 = 4,
    MDRV_SPI5 = 5
#else /* F1 */
    MDRV_SPI1 = 1,
    MDRV_SPI2 = 2
#endif
} mdrv_spi_id_t;

/* ------------------------------------------------------------------------- */
/* I2C instances                                                             */
/* ------------------------------------------------------------------------- */
typedef enum {
#if defined(MDRV_CAPS_FAMILY_H7)
    MDRV_I2C1 = 1,
    MDRV_I2C2 = 2,
    MDRV_I2C3 = 3,
    MDRV_I2C4 = 4
#elif defined(MDRV_CAPS_FAMILY_F4)
    MDRV_I2C1 = 1,
    MDRV_I2C2 = 2,
    MDRV_I2C3 = 3
#else /* F1 */
    MDRV_I2C1 = 1,
    MDRV_I2C2 = 2
#endif
} mdrv_i2c_id_t;

/* ------------------------------------------------------------------------- */
/* DMA controllers                                                           */
/* ------------------------------------------------------------------------- */
typedef enum {
#if MDRV_DMA_MAX_CONTROLLERS > 1U
    MDRV_DMA1 = 0,
    MDRV_DMA2 = 1
#else
    MDRV_DMA1 = 0
#endif
} mdrv_dma_ctrl_t;

/* ------------------------------------------------------------------------- */
/* CAN instances (only when the family has a CAN controller)                 */
/* ------------------------------------------------------------------------- */
#if MDRV_HAS_CAN
typedef enum {
#if defined(MDRV_CAPS_FAMILY_H7)
    MDRV_CAN1 = 1,
    MDRV_CAN2 = 2
#else /* F1 bxCAN */
    MDRV_CAN1 = 1
#endif
} mdrv_can_id_t;
#else
/** Placeholder type: no CAN instance exists on this part. */
typedef uint8_t mdrv_can_id_t;
#endif

#endif /* MDRV_CAPS_H */
