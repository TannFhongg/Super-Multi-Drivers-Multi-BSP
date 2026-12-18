/**
 * @file mdrv/types.h
 * @brief Common enums and helpers shared by the peripheral APIs.
 */
#ifndef MDRV_TYPES_H
#define MDRV_TYPES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "mdrv/compiler.h"
#include "mdrv/status.h"

MDRV_EXTERN_C_BEGIN

/** @brief Peripheral classes known to the clock and pinmux contracts. */
typedef enum {
    MDRV_PERIPH_I2C = 0, /**< I2C controller. */
    MDRV_PERIPH_SPI = 1, /**< SPI controller. */
    MDRV_PERIPH_UART = 2,/**< USART/UART. */
    MDRV_PERIPH_DMA = 3, /**< DMA controller (instance 0/1 = DMA1/DMA2). */
    MDRV_PERIPH_CAN = 4, /**< CAN / FDCAN controller. */
    MDRV_PERIPH_COUNT = 5
} mdrv_periph_t;

/** @brief Transfer engine selected in the configuration struct. */
typedef enum {
    MDRV_XFER_POLL = 0, /**< Blocking polling transfer. */
    MDRV_XFER_IRQ = 1,  /**< Interrupt-driven asynchronous transfer. */
    MDRV_XFER_DMA = 2   /**< DMA-driven asynchronous transfer. */
} mdrv_xfer_mode_t;

/** @brief Direction selector for directional operations (e.g. abort). */
typedef enum {
    MDRV_DIR_TX = 0,   /**< Transmit direction. */
    MDRV_DIR_RX = 1,   /**< Receive direction. */
    MDRV_DIR_BOTH = 2  /**< Both directions (abort all activity). */
} mdrv_dir_t;

/**
 * @brief Asynchronous completion event delivered to peripheral callbacks.
 *
 * Each async transfer produces exactly one terminal event
 * (@ref MDRV_EVENT_COMPLETE, @ref MDRV_EVENT_ERROR or @ref MDRV_EVENT_ABORTED).
 * No `START` event is emitted. Callbacks run in ISR context.
 */
typedef enum {
    MDRV_EVENT_COMPLETE = 0, /**< Transfer finished; @p st is MDRV_OK. */
    MDRV_EVENT_ERROR = 1,    /**< Transfer failed; @p st carries the cause. */
    MDRV_EVENT_ABORTED = 2   /**< Transfer cancelled; @p st is MDRV_ERR_ABORTED. */
} mdrv_xfer_event_t;

/**
 * @brief `timeout_ms` value meaning "do not wait": one non-blocking check.
 *
 * The operation polls the hardware once; if it cannot complete immediately the
 * function returns @ref MDRV_ERR_TIMEOUT. Applies to every blocking transfer.
 */
#define MDRV_TIMEOUT_NONBLOCKING (0U)

/** @brief `timeout_ms` value meaning "wait without a deadline" (discouraged). */
#define MDRV_TIMEOUT_FOREVER (0xFFFFFFFFU)

MDRV_EXTERN_C_END

#endif /* MDRV_TYPES_H */
