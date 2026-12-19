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
 * Applies to every blocking transfer. The hardware is started and checked once
 * without waiting; if the transfer is not complete the driver stops the
 * hardware, clears flags and returns @ref MDRV_ERR_TIMEOUT. No transfer keeps
 * running in the background after the call returns and the caller buffer is
 * never referenced again.
 */
#define MDRV_TIMEOUT_NONBLOCKING (0U)

/**
 * @brief `timeout_ms` value meaning "wait without a deadline" (discouraged).
 *
 * Explicit caller opt-in only; every internal hardware wait is otherwise
 * bounded by the `timeout_ms` passed to the API. Never use it in ISR context.
 */
#define MDRV_TIMEOUT_FOREVER (0xFFFFFFFFU)

/**
 * @brief Blocking-API buffer lifetime rule (all blocking transfer functions).
 *
 * Blocking transfers (`mdrv_*_write/read/transfer/write_read`) never leave a
 * background transfer behind: on @ref MDRV_ERR_TIMEOUT or any error the driver
 * stops the hardware, clears flags and returns the handle to idle before the
 * call returns. The caller buffer is not accessed after the function returns,
 * for any `timeout_ms` including @ref MDRV_TIMEOUT_NONBLOCKING. Blocking calls
 * never invoke the user callback; they consume completion internally.
 *
 * Stop-timeout exception (stuck hardware): "idle before return" and "buffer
 * no longer referenced" hold only once the hardware has actually stopped
 * (e.g. DMA channel EN reads 0, bounded wait). If the bounded stop times out
 * the call returns @ref MDRV_ERR_TIMEOUT and must NOT report the handle idle
 * or release the buffer: the direction stays marked active/stuck (is_busy
 * true), the owner claim/clock is retained, and the caller keeps the buffer
 * valid. A later bounded retry (abort/deinit) that observes EN=0 clears flags,
 * releases the buffer for reuse (only at EN=0) and, for an accepted active
 * async user transfer, delivers ABORTED exactly once (never twice): an abort
 * retry keeps the handle initialised and its claim/clock held, while a deinit
 * retry releases the slot (gating the clock if last owner) and clears the
 * handle. Blocking calls never invoke the user callback; no callback is
 * emitted for failed init/start rollback, rejected starts or idle abort.
 */

MDRV_EXTERN_C_END

#endif /* MDRV_TYPES_H */
