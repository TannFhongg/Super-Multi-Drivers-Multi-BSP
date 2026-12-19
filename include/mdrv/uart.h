/**
 * @file mdrv/uart.h
 * @brief USART/UART public API (poll, IRQ and DMA modes).
 *
 * Semantics shared by all peripheral APIs (docs/design/api-guidelines.md):
 * - Parameter validation happens before any register access.
 * - `timeout_ms == 0` means one non-blocking check (MDRV_TIMEOUT_NONBLOCKING).
 * - A zero-length transfer returns MDRV_OK without touching hardware.
 * - Async transfers borrow the caller's buffer until the terminal callback.
 * - Callbacks run in ISR context and fire exactly once per async transfer.
 * - Blocking transfers never leave a background transfer behind and never call
 *   the user callback; see @ref MDRV_TIMEOUT_NONBLOCKING.
 * - Error precedence: ARG -> STATE -> BUSY -> UNSUPPORTED -> TIMEOUT -> HW -> ABORTED.
 */
#ifndef MDRV_UART_H
#define MDRV_UART_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "mdrv/caps.h"
#include "mdrv/compiler.h"
#include "mdrv/dma.h"
#include "mdrv/status.h"
#include "mdrv/types.h"

MDRV_EXTERN_C_BEGIN

/** @brief Opaque caller-owned UART handle. */
typedef struct mdrv_uart {
    mdrv_priv_word_t priv[48]; /**< Reserved storage; do not access directly. */
} mdrv_uart_t;

/** @brief UART frame format. */
typedef enum {
    MDRV_UART_FMT_8N1 = 0, /**< 8 data bits, no parity, 1 stop bit (default). */
    MDRV_UART_FMT_8E1 = 1, /**< 8 data bits, even parity, 1 stop bit. */
    MDRV_UART_FMT_8O1 = 2, /**< 8 data bits, odd parity, 1 stop bit. */
    MDRV_UART_FMT_8N2 = 3, /**< 8 data bits, no parity, 2 stop bits. */
    MDRV_UART_FMT_7N1 = 4, /**< 7 data bits, no parity, 1 stop bit. */
    MDRV_UART_FMT_7E1 = 5, /**< 7 data bits, even parity, 1 stop bit. */
    MDRV_UART_FMT_7O1 = 6, /**< 7 data bits, odd parity, 1 stop bit. */
    MDRV_UART_FMT_9N1 = 7, /**< 9 data bits, no parity, 1 stop bit. */
    MDRV_UART_FMT_9E1 = 8, /**< 9 data bits, even parity, 1 stop bit. */
    MDRV_UART_FMT_9O1 = 9  /**< 9 data bits, odd parity, 1 stop bit. */
} mdrv_uart_format_t;

/** @brief UART completion callback (ISR context). */
typedef void (*mdrv_uart_cb_t)(mdrv_uart_t *u, mdrv_xfer_event_t ev, mdrv_status_t st, void *ctx);

/** @brief UART configuration (copied into the handle by mdrv_uart_init). */
typedef struct {
    uint32_t baud;            /**< Baud rate in bit/s; 0 is invalid. */
    mdrv_uart_format_t format;/**< Frame format. */
    mdrv_xfer_mode_t tx_mode; /**< TX engine: POLL, IRQ or DMA. */
    mdrv_xfer_mode_t rx_mode; /**< RX engine: POLL, IRQ or DMA. */
    mdrv_dma_t *tx_dma;       /**< Required when tx_mode == MDRV_XFER_DMA. */
    mdrv_dma_t *rx_dma;       /**< Required when rx_mode == MDRV_XFER_DMA. */
    uint8_t *rx_ring;         /**< Optional RX ring storage for IRQ mode (may be NULL). */
    size_t rx_ring_len;       /**< Ring length in bytes (0 if rx_ring is NULL). */
    mdrv_uart_cb_t cb;        /**< Completion callback in ISR context; may be NULL. */
    void *cb_ctx;             /**< Opaque pointer passed to @c cb. */
} mdrv_uart_config_t;

/** @brief Default configuration: 115200 8N1, polling TX/RX, no callback. */
#ifdef __cplusplus
#define MDRV_UART_CONFIG_DEFAULT                                                               \
    {                                                                                          \
        115200U, MDRV_UART_FMT_8N1, MDRV_XFER_POLL, MDRV_XFER_POLL, nullptr, nullptr, nullptr, \
            0U, nullptr, nullptr                                                               \
    }
#else
#define MDRV_UART_CONFIG_DEFAULT                                                               \
    {                                                                                          \
        .baud = 115200U, .format = MDRV_UART_FMT_8N1, .tx_mode = MDRV_XFER_POLL,               \
        .rx_mode = MDRV_XFER_POLL, .tx_dma = NULL, .rx_dma = NULL, .rx_ring = NULL,            \
        .rx_ring_len = 0U, .cb = NULL, .cb_ctx = NULL                                          \
    }
#endif

/**
 * @brief Initialise a UART instance.
 *
 * @param u   Caller-owned handle storage.
 * @param id  UART instance (must exist on the selected family per caps.h).
 * @param cfg Configuration (copied; need not outlive the call).
 * @return MDRV_OK, MDRV_ERR_ARG (NULL, bad baud/format, missing DMA handle, bad
 *         ring, clock not feasible), MDRV_ERR_STATE (already initialised),
 *         MDRV_ERR_UNSUPPORTED, MDRV_ERR_BUSY (DMA channel busy).
 * @note v1.0 uses 16x oversampling (OVER8=0) on all families. Baud selection
 *       follows docs/hw/timing-uart.md: the rounded divisor must be in range
 *       and the exact baud error must be <= 2 %, otherwise MDRV_ERR_ARG is
 *       returned before any register is accessed (ADR-0013).
 * @note task-safe, not ISR-safe, not reentrant.
 */
MDRV_NODISCARD mdrv_status_t mdrv_uart_init(mdrv_uart_t *u, mdrv_uart_id_t id,
                                            const mdrv_uart_config_t *cfg);

/**
 * @brief Disable the UART, release DMA/IRQs and clear the handle.
 *
 * If an async transfer is active it is aborted and the callback receives
 * MDRV_EVENT_ABORTED once before the function returns. Idempotent.
 *
 * The owner slot is released only after the peripheral is quiesced: NVIC
 * line and interrupt sources masked, pending IRQ cleared, DMA request lines
 * disabled and any bound DMA channel stopped (EN=0 observed; bounded retry
 * if it was stuck). If hardware stop fails with MDRV_ERR_TIMEOUT, the call
 * returns MDRV_ERR_TIMEOUT, emits no ABORTED yet, keeps the handle
 * initialised and its owner slot claimed, leaves the borrowed buffer
 * required to stay valid, and a later deinit retry that observes EN=0 clears
 * flags, emits ABORTED exactly once for the accepted active transfer, then
 * releases the slot (gating the clock if last owner) and clears the handle.
 * A successful mdrv_uart_abort() stops the active transfer(s), emits ABORTED
 * once per active direction, and keeps the handle initialised and the owner
 * slot claimed for reuse. No callback is emitted for failed init/start
 * rollback, rejected starts, zero-length transfers, blocking operations or
 * idle abort.
 *
 * @param u Handle.
 * @return MDRV_OK, MDRV_ERR_ARG (NULL), MDRV_ERR_TIMEOUT (hardware did not
 *         quiesce within the bounded stop; handle/slot retained, no callback
 *         emitted yet).
 * @note task-safe, not ISR-safe.
 */
MDRV_NODISCARD mdrv_status_t mdrv_uart_deinit(mdrv_uart_t *u);

/**
 * @brief Blocking write of @p len bytes.
 *
 * Uses the configured TX engine: POLL polls directly; IRQ/DMA run the
 * interrupt/DMA path internally and wait for completion up to @p timeout_ms.
 * The user callback is not invoked and the handle is idle again when the call
 * returns, including on TIMEOUT/error (hardware stopped, flags cleared).
 * timeout_ms == 0 performs one non-blocking check and returns TIMEOUT if the
 * transfer is not complete; the buffer is never accessed after return.
 * Exception: if the internal bounded hardware stop times out (e.g. DMA EN
 * stuck), the call returns MDRV_ERR_TIMEOUT with the direction left
 * active/stuck (mdrv_uart_is_busy() stays true); the caller keeps @p buf
 * valid until a later mdrv_uart_abort()/mdrv_uart_deinit() observes the
 * hardware stopped. Blocking calls never invoke the user callback.
 *
 * @param u          Initialised handle.
 * @param buf        Data to send (not modified).
 * @param len        Byte count; 0 returns MDRV_OK without touching hardware.
 * @param timeout_ms 0 = non-blocking; MDRV_TIMEOUT_FOREVER = wait forever.
 * @return MDRV_OK, MDRV_ERR_ARG (NULL buf with len > 0), MDRV_ERR_STATE,
 *         MDRV_ERR_BUSY, MDRV_ERR_TIMEOUT (transfer incomplete or hardware
 *         stop timed out, see above), MDRV_ERR_DMA.
 * @note task-safe, not ISR-safe.
 */
MDRV_NODISCARD mdrv_status_t mdrv_uart_write(mdrv_uart_t *u, const uint8_t *buf, size_t len,
                                             uint32_t timeout_ms);

/**
 * @brief Blocking read of @p len bytes.
 *
 * In IRQ mode with an RX ring configured, bytes are taken from the ring first
 * and then received into the destination until @p len is satisfied.
 * When an error flag (FRAMING/PARITY/OVERRUN) is set together with RXNE, the
 * received byte is still read (to clear the flag) and delivered to @p buf; the
 * call returns the error status for that byte after stopping. In IRQ-ring mode
 * a byte received with an error flag is dropped from the ring and the error is
 * reported to the callback as MDRV_EVENT_ERROR. Blocking reads never invoke the
 * user callback; the handle is idle on return for every outcome except a
 * bounded hardware-stop timeout, which leaves the direction active/stuck and
 * keeps @p buf valid (see mdrv_uart_write()).
 *
 * @param u          Initialised handle.
 * @param buf        Destination buffer.
 * @param len        Byte count; 0 returns MDRV_OK without touching hardware.
 * @param timeout_ms 0 = non-blocking; MDRV_TIMEOUT_FOREVER = wait forever.
 * @return MDRV_OK, MDRV_ERR_ARG, MDRV_ERR_STATE, MDRV_ERR_BUSY, MDRV_ERR_TIMEOUT,
 *         MDRV_ERR_FRAMING, MDRV_ERR_PARITY, MDRV_ERR_OVERRUN.
 * @note task-safe, not ISR-safe.
 */
MDRV_NODISCARD mdrv_status_t mdrv_uart_read(mdrv_uart_t *u, uint8_t *buf, size_t len,
                                            uint32_t timeout_ms);

/**
 * @brief Start an asynchronous write.
 *
 * Arg/state/busy/unsupported rejection leaves the handle and any in-flight
 * transfer unchanged. Once accepted, the buffer is borrowed: @p buf (and the
 * callback context) must stay valid until the terminal event is delivered.
 * If a later abort/deinit times out because the DMA channel EN did not clear
 * (MDRV_ERR_TIMEOUT, no ABORTED yet), the hardware may still access @p buf:
 * keep it valid until a bounded retry observes EN=0 and delivers ABORTED
 * exactly once (or the transfer completes with its terminal event).
 *
 * @param u   Initialised handle.
 * @param buf Borrowed buffer; must stay valid until the terminal callback.
 * @param len Byte count; 0 returns MDRV_OK and emits no callback.
 * @return MDRV_OK, MDRV_ERR_ARG, MDRV_ERR_STATE, MDRV_ERR_BUSY,
 *         MDRV_ERR_UNSUPPORTED (POLL mode).
 * @note task-safe, not ISR-safe. Starting a new transfer from inside the
 *       completion callback is not supported.
 */
MDRV_NODISCARD mdrv_status_t mdrv_uart_write_async(mdrv_uart_t *u, const uint8_t *buf, size_t len);

/**
 * @brief Start an asynchronous read.
 *
 * Same rejection, ownership and stuck-stop lifetime rules as
 * mdrv_uart_write_async() (a BUSY rejection never disturbs an active
 * transfer; a timed-out abort/deinit keeps the buffer borrowed until EN=0 is
 * observed and ABORTED is delivered once).
 *
 * @param u   Initialised handle.
 * @param buf Borrowed buffer; must stay valid until the terminal callback.
 * @param len Byte count; 0 returns MDRV_OK and emits no callback.
 * @return MDRV_OK, MDRV_ERR_ARG, MDRV_ERR_STATE, MDRV_ERR_BUSY,
 *         MDRV_ERR_UNSUPPORTED (POLL mode).
 * @note task-safe, not ISR-safe.
 */
MDRV_NODISCARD mdrv_status_t mdrv_uart_read_async(mdrv_uart_t *u, uint8_t *buf, size_t len);

/**
 * @brief Abort active asynchronous transfer(s).
 *
 * Stops hardware immediately, clears flags and emits MDRV_EVENT_ABORTED once
 * per active direction. If nothing is active returns MDRV_OK with no callback.
 * ABORTED is emitted synchronously from the calling task context with the
 * handle's interrupts masked (documented exception to the ISR-context rule)
 * only after the affected hardware has actually stopped (interrupt sources
 * masked, EN=0 observed for DMA); the callback must be ISR-safe. A successful
 * abort leaves the handle initialised and its owner slot claimed; only
 * mdrv_uart_deinit() releases the instance and clears the handle. If a DMA
 * channel EN does not clear within the bounded stop, returns MDRV_ERR_TIMEOUT
 * and emits no ABORTED for that direction: the transfer stays active/stuck,
 * the borrowed buffer and callback context must remain valid, and a later
 * abort/deinit retry that observes EN=0 releases the buffer for reuse and
 * delivers ABORTED exactly once for that direction. The abort retry then
 * keeps the handle initialised and the slot claimed; the deinit retry
 * releases the slot (gating the clock if last owner) and clears the handle.
 * No callback is emitted for blocking calls, failed init/start rollback,
 * rejected starts, zero-length transfers or idle abort. Calling abort/deinit
 * from inside a callback is not supported. A blocking call in progress on the
 * same handle is not affected by abort from another context (blocking calls
 * are not reentrant).
 *
 * @param u   Handle.
 * @param dir Direction to abort (MDRV_DIR_TX, MDRV_DIR_RX or MDRV_DIR_BOTH).
 * @return MDRV_OK, MDRV_ERR_ARG (NULL or bad dir), MDRV_ERR_STATE,
 *         MDRV_ERR_TIMEOUT (hardware stop timed out; direction stays active).
 * @note task-safe, not ISR-safe, not reentrant.
 */
MDRV_NODISCARD mdrv_status_t mdrv_uart_abort(mdrv_uart_t *u, mdrv_dir_t dir);

/**
 * @brief Number of bytes buffered in the IRQ RX ring.
 *
 * @param u Handle.
 * @return Byte count (0 if no ring or handle invalid).
 * @note ISR-safe, task-safe, reentrant.
 */
size_t mdrv_uart_rx_ring_count(const mdrv_uart_t *u);

/**
 * @brief Read buffered bytes from the IRQ RX ring without blocking.
 *
 * @param u        Handle.
 * @param buf      Destination buffer.
 * @param len      Maximum bytes to copy.
 * @param out_read Number of bytes actually copied (must be non-NULL).
 * @return MDRV_OK, MDRV_ERR_ARG (NULL buf/out_read with len > 0), MDRV_ERR_STATE.
 * @note task-safe, not ISR-safe.
 */
MDRV_NODISCARD mdrv_status_t mdrv_uart_rx_ring_read(mdrv_uart_t *u, uint8_t *buf, size_t len,
                                                    size_t *out_read);

/**
 * @brief Query whether TX or RX has an active async transfer.
 *
 * @param u   Handle.
 * @param dir Direction to query (MDRV_DIR_BOTH tests both).
 * @return `true` if the selected direction(s) are active, including while a
 *         direction is stuck after a timed-out abort/deinit (DMA EN not yet
 *         clear); `false` when idle.
 * @note ISR-safe, task-safe, reentrant.
 */
bool mdrv_uart_is_busy(const mdrv_uart_t *u, mdrv_dir_t dir);

MDRV_EXTERN_C_END

#endif /* MDRV_UART_H */
