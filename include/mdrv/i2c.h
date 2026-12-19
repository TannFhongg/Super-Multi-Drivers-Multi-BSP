/**
 * @file mdrv/i2c.h
 * @brief I2C controller public API with bus/device split (ADR-0005).
 *
 * A bus handle (@ref mdrv_i2c_bus_t) owns the peripheral timing and transfer
 * engine; a device (@ref mdrv_i2c_device_t) carries the 7-bit address and an
 * optional transfer timeout override. Combined write-then-read uses a repeated
 * START (no STOP between the two phases).
 */
#ifndef MDRV_I2C_H
#define MDRV_I2C_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "mdrv/caps.h"
#include "mdrv/compiler.h"
#include "mdrv/dma.h"
#include "mdrv/status.h"
#include "mdrv/types.h"

MDRV_EXTERN_C_BEGIN

/** @brief Opaque caller-owned I2C bus handle. */
typedef struct mdrv_i2c_bus {
    mdrv_priv_word_t priv[48]; /**< Reserved storage; do not access directly. */
} mdrv_i2c_bus_t;

/** @brief I2C bus speed class. */
typedef enum {
    MDRV_I2C_SPEED_STANDARD = 0, /**< Up to 100 kHz. */
    MDRV_I2C_SPEED_FAST = 1,     /**< Up to 400 kHz. */
    MDRV_I2C_SPEED_FAST_PLUS = 2 /**< Up to 1 MHz; requires MDRV_HAS_I2C_FAST_MODE_PLUS. */
} mdrv_i2c_speed_t;

/** @brief I2C completion callback (ISR context). */
typedef void (*mdrv_i2c_cb_t)(mdrv_i2c_bus_t *bus, mdrv_xfer_event_t ev, mdrv_status_t st,
                              void *ctx);

/** @brief I2C bus configuration (copied by mdrv_i2c_bus_init). */
typedef struct {
    mdrv_i2c_speed_t speed;  /**< Bus speed class. */
    uint32_t scl_hz;         /**< Actual SCL frequency target in Hz; 0 is invalid. */
    mdrv_xfer_mode_t mode;   /**< Transfer engine: POLL, IRQ or DMA. */
    mdrv_dma_t *tx_dma;      /**< Required when mode == MDRV_XFER_DMA. */
    mdrv_dma_t *rx_dma;      /**< Required when mode == MDRV_XFER_DMA. */
    mdrv_i2c_cb_t cb;        /**< Completion callback in ISR context; may be NULL. */
    void *cb_ctx;            /**< Opaque pointer passed to @c cb. */
} mdrv_i2c_bus_config_t;

/** @brief Default bus configuration: standard mode, 100 kHz, polling. */
#ifdef __cplusplus
#define MDRV_I2C_BUS_CONFIG_DEFAULT                                                            \
    { MDRV_I2C_SPEED_STANDARD, 100000U, MDRV_XFER_POLL, nullptr, nullptr, nullptr, nullptr }
#else
#define MDRV_I2C_BUS_CONFIG_DEFAULT                                                            \
    {                                                                                          \
        .speed = MDRV_I2C_SPEED_STANDARD, .scl_hz = 100000U, .mode = MDRV_XFER_POLL,           \
        .tx_dma = NULL, .rx_dma = NULL, .cb = NULL, .cb_ctx = NULL                             \
    }
#endif

/** @brief I2C device descriptor (7-bit address). */
typedef struct {
    uint8_t addr_7bit;    /**< 7-bit address (0x00..0x7F); 0x00 is the general call. */
    uint32_t timeout_ms;  /**< Per-transfer timeout override; 0 = use caller's timeout_ms. */
} mdrv_i2c_device_t;

/** @brief Default device: address 0x00, no timeout override. */
#ifdef __cplusplus
#define MDRV_I2C_DEVICE_DEFAULT { 0U, 0U }
#else
#define MDRV_I2C_DEVICE_DEFAULT { .addr_7bit = 0U, .timeout_ms = 0U }
#endif

/**
 * @brief Initialise an I2C bus (timing registers, pins via board_pinmux).
 *
 * @param bus Caller-owned handle.
 * @param id  I2C instance (must exist on the selected family per caps.h).
 * @param cfg Bus configuration (copied).
 * @return MDRV_OK, MDRV_ERR_ARG (NULL, infeasible timing for the kernel clock),
 *         MDRV_ERR_STATE, MDRV_ERR_UNSUPPORTED (Fast-mode Plus on F1/F4),
 *         MDRV_ERR_BUSY (DMA channel busy).
 * @note task-safe, not ISR-safe.
 */
MDRV_NODISCARD mdrv_status_t mdrv_i2c_bus_init(mdrv_i2c_bus_t *bus, mdrv_i2c_id_t id,
                                               const mdrv_i2c_bus_config_t *cfg);

/**
 * @brief De-initialise the bus, aborting any active transfer (callback ABORTED).
 *
 * If a transfer is active it is stopped and ABORTED is emitted once, but only
 * after the hardware is quiesced (STOP issued, flags cleared, bounded stop).
 * If the bounded hardware stop times out (e.g. a bound DMA channel EN does not
 * clear), returns MDRV_ERR_TIMEOUT with no ABORTED yet, keeps the handle
 * initialised and its claim held, and keeps the borrowed buffers valid until
 * a later deinit/abort retry observes the hardware stopped and delivers
 * ABORTED exactly once. A successful deinit releases the claim and clears the
 * handle.
 *
 * @param bus Handle.
 * @return MDRV_OK, MDRV_ERR_ARG, MDRV_ERR_TIMEOUT (stop timed out; handle and
 *         buffers retained, no callback emitted yet).
 * @note task-safe, not ISR-safe. Idempotent.
 */
MDRV_NODISCARD mdrv_status_t mdrv_i2c_bus_deinit(mdrv_i2c_bus_t *bus);

/**
 * @brief Blocking write of @p len bytes to a device.
 *
 * A non-zero `dev->timeout_ms` overrides the `timeout_ms` argument (including
 * when the argument is MDRV_TIMEOUT_FOREVER). Blocking transfers never invoke
 * the user callback and leave the bus idle on return; timeout_ms == 0 performs
 * one non-blocking check and returns TIMEOUT if incomplete (STOP is issued).
 *
 * @param bus        Initialised bus.
 * @param dev        Device descriptor.
 * @param buf        Data to write (const; not modified).
 * @param len        Byte count; 0 returns MDRV_OK without touching hardware.
 * @param timeout_ms 0 = non-blocking; MDRV_TIMEOUT_FOREVER = wait forever.
 * @return MDRV_OK, MDRV_ERR_ARG, MDRV_ERR_STATE, MDRV_ERR_BUSY, MDRV_ERR_NACK,
 *         MDRV_ERR_BUS, MDRV_ERR_OVERRUN, MDRV_ERR_TIMEOUT, MDRV_ERR_DMA.
 * @note task-safe, not ISR-safe.
 */
MDRV_NODISCARD mdrv_status_t mdrv_i2c_write(mdrv_i2c_bus_t *bus, const mdrv_i2c_device_t *dev,
                                            const uint8_t *buf, size_t len, uint32_t timeout_ms);

/**
 * @brief Blocking read of @p len bytes from a device.
 *
 * A non-zero `dev->timeout_ms` overrides the `timeout_ms` argument. Blocking
 * transfers never invoke the user callback and leave the bus idle on return;
 * timeout_ms == 0 performs one non-blocking check and returns TIMEOUT if
 * incomplete (STOP is issued).
 *
 * @param bus        Initialised bus.
 * @param dev        Device descriptor.
 * @param buf        Destination buffer.
 * @param len        Byte count; 0 returns MDRV_OK without touching hardware.
 * @param timeout_ms 0 = non-blocking; MDRV_TIMEOUT_FOREVER = wait forever.
 * @return MDRV_OK, MDRV_ERR_ARG, MDRV_ERR_STATE, MDRV_ERR_BUSY, MDRV_ERR_NACK,
 *         MDRV_ERR_BUS, MDRV_ERR_OVERRUN, MDRV_ERR_TIMEOUT, MDRV_ERR_DMA.
 * @note task-safe, not ISR-safe.
 */
MDRV_NODISCARD mdrv_status_t mdrv_i2c_read(mdrv_i2c_bus_t *bus, const mdrv_i2c_device_t *dev,
                                           uint8_t *buf, size_t len, uint32_t timeout_ms);

/**
 * @brief Blocking combined write-then-read with a repeated START.
 *
 * Sends @p tx_len bytes (if any), issues a repeated START without a STOP, then
 * reads @p rx_len bytes and finishes with STOP. When exactly one length is
 * zero the call is a plain read (tx_len == 0) or a plain write (rx_len == 0)
 * with no repeated START. Both zero returns MDRV_OK without hardware access.
 *
 * @param bus        Initialised bus.
 * @param dev        Device descriptor.
 * @param tx         Data to write; may be NULL when tx_len == 0.
 * @param tx_len     Bytes to write.
 * @param rx         Destination buffer; may be NULL when rx_len == 0.
 * @param rx_len     Bytes to read.
 * @param timeout_ms Overall timeout; 0 = non-blocking.
 * @return MDRV_OK, MDRV_ERR_ARG (both lengths 0 is MDRV_OK without HW access),
 *         MDRV_ERR_STATE, MDRV_ERR_BUSY, MDRV_ERR_NACK, MDRV_ERR_BUS, MDRV_ERR_OVERRUN,
 *         MDRV_ERR_TIMEOUT, MDRV_ERR_ABORTED, MDRV_ERR_DMA.
 * @note task-safe, not ISR-safe.
 */
MDRV_NODISCARD mdrv_status_t mdrv_i2c_write_read(mdrv_i2c_bus_t *bus,
                                                 const mdrv_i2c_device_t *dev, const uint8_t *tx,
                                                 size_t tx_len, uint8_t *rx, size_t rx_len,
                                                 uint32_t timeout_ms);

/**
 * @brief Start an asynchronous write.
 *
 * @param bus Initialised bus.
 * @param dev Device descriptor (must outlive the transfer).
 * @param buf Borrowed buffer until the terminal callback.
 * @param len Byte count; 0 returns MDRV_OK and emits no callback.
 * @return MDRV_OK, MDRV_ERR_ARG, MDRV_ERR_STATE, MDRV_ERR_BUSY,
 *         MDRV_ERR_UNSUPPORTED (POLL mode).
 * @note task-safe, not ISR-safe. Starting a new transfer from inside the
 *       completion callback is not supported.
 */
MDRV_NODISCARD mdrv_status_t mdrv_i2c_write_async(mdrv_i2c_bus_t *bus,
                                                  const mdrv_i2c_device_t *dev, const uint8_t *buf,
                                                  size_t len);

/**
 * @brief Start an asynchronous read.
 *
 * @param bus Initialised bus.
 * @param dev Device descriptor (must outlive the transfer).
 * @param buf Borrowed buffer until the terminal callback.
 * @param len Byte count; 0 returns MDRV_OK and emits no callback.
 * @return MDRV_OK, MDRV_ERR_ARG, MDRV_ERR_STATE, MDRV_ERR_BUSY,
 *         MDRV_ERR_UNSUPPORTED (POLL mode).
 * @note task-safe, not ISR-safe.
 */
MDRV_NODISCARD mdrv_status_t mdrv_i2c_read_async(mdrv_i2c_bus_t *bus,
                                                 const mdrv_i2c_device_t *dev, uint8_t *buf,
                                                 size_t len);

/**
 * @brief Abort the active asynchronous transfer.
 *
 * Stops the hardware, issues STOP, clears flags and emits MDRV_EVENT_ABORTED
 * once from the calling task context with interrupts masked, only after the
 * hardware has actually stopped (bounded). Returns MDRV_OK with no callback
 * when nothing is active. A successful abort keeps the handle initialised and
 * its claim held for reuse; only a successful deinit releases the claim and
 * clears the handle (a failed-init rollback clears only the new slot claimed
 * by the failed init, with no callback). If the bounded stop times out,
 * returns MDRV_ERR_TIMEOUT with no ABORTED yet: the transfer stays
 * active/stuck and the borrowed buffers stay valid until a later abort/deinit
 * retry observes the hardware stopped (EN=0), releases the buffer for reuse
 * and delivers ABORTED exactly once for the accepted active async transfer.
 * The abort retry then keeps the handle initialised and the claim held; the
 * deinit retry releases the claim and clears the handle. No callback is
 * emitted for blocking calls, failed init/start rollback, rejected starts,
 * zero-length transfers or idle abort. Rejected starts
 * (ARG/STATE/BUSY/UNSUPPORTED) leave any in-flight transfer untouched.
 *
 * @param bus Handle.
 * @return MDRV_OK, MDRV_ERR_ARG, MDRV_ERR_STATE, MDRV_ERR_TIMEOUT (stop timed
 *         out; transfer stays active/stuck, buffers retained, no callback yet).
 * @note task-safe, not ISR-safe, not reentrant.
 */
MDRV_NODISCARD mdrv_status_t mdrv_i2c_abort(mdrv_i2c_bus_t *bus);

/**
 * @brief Run bus recovery (9 SCL pulses + STOP) through the BSP hook and
 *        re-initialise the peripheral with the stored configuration.
 *
 * @param bus Handle.
 * @return MDRV_OK, MDRV_ERR_ARG, MDRV_ERR_STATE, MDRV_ERR_BUS if the bus
 *         could not be released.
 * @note task-safe, not ISR-safe.
 */
MDRV_NODISCARD mdrv_status_t mdrv_i2c_bus_recover(mdrv_i2c_bus_t *bus);

/**
 * @brief Query whether an async transfer is active.
 *
 * @param bus Handle.
 * @return `true` if busy.
 * @note ISR-safe, task-safe, reentrant.
 */
bool mdrv_i2c_is_busy(const mdrv_i2c_bus_t *bus);

MDRV_EXTERN_C_END

#endif /* MDRV_I2C_H */
