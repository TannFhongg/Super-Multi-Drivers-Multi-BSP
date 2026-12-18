/**
 * @file mdrv/status.h
 * @brief Single error model shared by every mdrv API.
 *
 * Every function that can fail returns @ref mdrv_status_t. Status codes are
 * stable ABI values (never renumbered). `MDRV_OK` is always 0.
 */
#ifndef MDRV_STATUS_H
#define MDRV_STATUS_H

#include <stdint.h>

#include "mdrv/compiler.h"

MDRV_EXTERN_C_BEGIN

/**
 * @brief Result of an mdrv operation.
 *
 * Error precedence when several conditions hold at once (see
 * docs/design/api-guidelines.md §Error semantics):
 *   1. @ref MDRV_ERR_ARG       — invalid argument (NULL, bad range, bad clock)
 *   2. @ref MDRV_ERR_STATE     — handle not initialised / wrong lifecycle state
 *   3. @ref MDRV_ERR_BUSY      — an async transfer is already active
 *   4. @ref MDRV_ERR_UNSUPPORTED — feature not available on this family/part
 *   5. @ref MDRV_ERR_TIMEOUT   — deadline elapsed while waiting
 *   6. Hardware / transport errors (@ref MDRV_ERR_NACK, @ref MDRV_ERR_BUS,
 *      @ref MDRV_ERR_OVERRUN, @ref MDRV_ERR_FRAMING, @ref MDRV_ERR_PARITY,
 *      @ref MDRV_ERR_DMA)
 *   7. @ref MDRV_ERR_ABORTED   — transfer cancelled by `mdrv_*_abort`
 */
typedef enum {
    MDRV_OK = 0,               /**< Operation completed successfully. */
    MDRV_ERR_ARG = 1,          /**< Invalid argument or infeasible configuration. */
    MDRV_ERR_STATE = 2,        /**< Handle not initialised or wrong lifecycle state. */
    MDRV_ERR_BUSY = 3,         /**< Resource (handle, DMA channel) is busy. */
    MDRV_ERR_TIMEOUT = 4,      /**< Operation did not finish within timeout_ms. */
    MDRV_ERR_UNSUPPORTED = 5,  /**< Feature not supported by this family/part/mode. */
    MDRV_ERR_NACK = 6,         /**< I2C address or data byte was not acknowledged. */
    MDRV_ERR_BUS = 7,          /**< Bus error, arbitration lost or protocol violation. */
    MDRV_ERR_OVERRUN = 8,      /**< Data overrun (UART RX, SPI OVR, I2C OVR, ring full). */
    MDRV_ERR_FRAMING = 9,      /**< UART framing error (stop bit missing). */
    MDRV_ERR_PARITY = 10,      /**< UART parity error. */
    MDRV_ERR_DMA = 11,         /**< DMA transfer error (TE/FE/DME or channel fault). */
    MDRV_ERR_ABORTED = 12,     /**< Transfer was cancelled by an abort request. */
    MDRV_ERR_COUNT = 13        /**< Number of status codes (sentinel, never returned). */
} mdrv_status_t;

/**
 * @brief Return a constant human-readable name for a status code.
 *
 * @param s Status code.
 * @return Static string; never NULL. Unknown values return "MDRV_ERR_UNKNOWN".
 * @note ISR-safe, task-safe, reentrant.
 */
const char *mdrv_status_str(mdrv_status_t s);

MDRV_EXTERN_C_END

#endif /* MDRV_STATUS_H */
