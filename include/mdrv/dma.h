/**
 * @file mdrv/dma.h
 * @brief DMA controller core API (shared by all peripheral drivers).
 *
 * A driver binds an `mdrv_dma_t *` in its configuration; the DMA core owns the
 * channel/stream, request mapping, cache maintenance and completion callback.
 * Applications use the same API directly for memory-to-memory transfers.
 *
 * @note All functions in this header are task-safe and not ISR-safe unless
 *       marked otherwise. Callbacks run in ISR context.
 */
#ifndef MDRV_DMA_H
#define MDRV_DMA_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "mdrv/caps.h"
#include "mdrv/compiler.h"
#include "mdrv/status.h"
#include "mdrv/types.h"

MDRV_EXTERN_C_BEGIN

/** @brief Opaque caller-owned DMA channel handle. */
typedef struct mdrv_dma {
    mdrv_priv_word_t priv[24]; /**< Reserved storage; do not access directly. */
} mdrv_dma_t;

/** @brief DMA transfer completion callback (ISR context). */
typedef void (*mdrv_dma_cb_t)(mdrv_dma_t *d, mdrv_xfer_event_t ev, mdrv_status_t st, void *ctx);

/** @brief Data width of one DMA item. */
typedef enum {
    MDRV_DMA_WIDTH_8 = 0,  /**< 8-bit items. */
    MDRV_DMA_WIDTH_16 = 1, /**< 16-bit items. */
    MDRV_DMA_WIDTH_32 = 2  /**< 32-bit items. */
} mdrv_dma_width_t;

/** @brief Transfer direction of a DMA channel. */
typedef enum {
    MDRV_DMA_MEM2PERIPH = 0, /**< Memory to peripheral (TX). */
    MDRV_DMA_PERIPH2MEM = 1, /**< Peripheral to memory (RX). */
    MDRV_DMA_MEM2MEM = 2     /**< Memory to memory (test/example only). */
} mdrv_dma_dir_t;

/** @brief Channel priority (0 = lowest, 3 = highest). */
typedef enum {
    MDRV_DMA_PRIO_LOW = 0,
    MDRV_DMA_PRIO_MEDIUM = 1,
    MDRV_DMA_PRIO_HIGH = 2,
    MDRV_DMA_PRIO_VERY_HIGH = 3
} mdrv_dma_prio_t;

/**
 * @brief DMA channel configuration.
 *
 * One `mdrv_dma_t` is initialised per transfer direction: the application
 * creates a TX handle and an RX handle, each with its own channel/stream and
 * request line. A peripheral driver bound to `tx_dma`/`rx_dma` uses the claimed
 * channel as-is and programs only memory address and count per transfer; it
 * never rewrites @c channel or @c request.
 *
 * @c channel and @c request have family-specific meanings:
 * - F1: @c channel is 1..7 (fixed mapping, no DMAMUX); @c request is ignored.
 * - F4: @c channel is the stream 0..7; @c request is the CHSEL value 0..7.
 * - H7: @c channel is the stream 0..7; @c request is the DMAMUX1 request line.
 */
typedef struct {
    mdrv_dma_ctrl_t ctrl;     /**< DMA controller (MDRV_DMA1 / MDRV_DMA2). */
    uint8_t channel;          /**< Channel (F1: 1..7) or stream (F4/H7: 0..7). */
    uint8_t request;          /**< Request/CHSEL selector (see above). */
    mdrv_dma_width_t width;   /**< Memory and peripheral item width. */
    mdrv_dma_prio_t priority; /**< Channel priority. */
    bool circular;            /**< Circular mode for RX (repeat on wrap). */
    mdrv_dma_cb_t cb;         /**< Completion callback in ISR context; may be NULL. */
    void *cb_ctx;             /**< Opaque pointer passed to @c cb. */
} mdrv_dma_config_t;

/**
 * @brief Default configuration: DMA1 channel/stream 1, 8-bit, medium priority, no callback.
 * On F1 channel 1 is valid (1..7); on F4/H7 it selects stream 1.
 */
#ifdef __cplusplus
#define MDRV_DMA_CONFIG_DEFAULT                                                                \
    {                                                                                          \
        MDRV_DMA1, 1U, 0U, MDRV_DMA_WIDTH_8, MDRV_DMA_PRIO_MEDIUM, false, nullptr, nullptr     \
    }
#else
#define MDRV_DMA_CONFIG_DEFAULT                                                                \
    {                                                                                          \
        .ctrl = MDRV_DMA1, .channel = 1U, .request = 0U, .width = MDRV_DMA_WIDTH_8,            \
        .priority = MDRV_DMA_PRIO_MEDIUM, .circular = false, .cb = NULL, .cb_ctx = NULL        \
    }
#endif

/**
 * @brief Initialise a DMA channel and claim the underlying stream/channel.
 *
 * The controller bus clock is shared by all channels/streams of that
 * controller: it is enabled when the first handle on the controller is
 * initialised and is gated off only when the last handle of that controller
 * is released by a successful mdrv_dma_deinit() (or a failed-init rollback).
 * mdrv_dma_abort() never releases a claim or gates the clock. Initialising
 * one channel must never reset or disable the clock of another active channel
 * on the same controller.
 *
 * If the stream/channel still has EN set, the implementation performs a
 * bounded wait for EN=0 before reprogramming it (never unbounded, never
 * reprogramming an active channel). If EN does not clear within that internal
 * bound the call fails with MDRV_ERR_TIMEOUT, starts no transfer, emits no
 * callback, and rolls back only the new claim taken by this call (the slot is
 * cleared only if this call set it; an existing owner is never disturbed). The
 * channel is never reported idle or reused, and the handle is not left
 * initialised.
 *
 * @param d   Caller-owned handle storage.
 * @param cfg Channel configuration (copied; need not outlive the call).
 * @return MDRV_OK, MDRV_ERR_ARG (NULL, invalid channel/request), MDRV_ERR_STATE
 *         (handle already initialised), MDRV_ERR_BUSY (stream/channel already
 *         claimed by another handle), MDRV_ERR_TIMEOUT (channel did not
 *         become idle within the bounded internal wait; new claim rolled
 *         back, no callback).
 * @note task-safe, not ISR-safe, not reentrant per handle.
 */
MDRV_NODISCARD mdrv_status_t mdrv_dma_init(mdrv_dma_t *d, const mdrv_dma_config_t *cfg);

/**
 * @brief Stop the channel, release the stream/channel and clear the handle.
 *
 * If an async transfer is active it is aborted and, once the channel EN bit
 * has actually cleared, the callback receives MDRV_EVENT_ABORTED exactly once
 * synchronously from the calling task context (with handle interrupts masked)
 * before the function returns. Only then are the owner slot released, the
 * handle cleared and the controller clock gated off if it was the last owner
 * on that controller. Idempotent: calling it on an uninitialised handle
 * returns MDRV_OK. If EN does not clear within the bounded internal wait, the
 * call returns MDRV_ERR_TIMEOUT, emits no callback yet, keeps the owner slot
 * claimed and the controller clock enabled, and leaves the handle busy so a
 * later mdrv_dma_deinit() retry can complete the release; the borrowed buffer
 * stays valid until ABORTED is eventually delivered on EN=0. A deinit retry
 * that observes EN=0 emits ABORTED once (for an accepted active async
 * transfer), releases the slot, gates the clock if last owner and clears the
 * handle. No callback is emitted for blocking operations, failed init/start
 * rollback, zero-length transfers or idle abort.
 *
 * @param d Handle.
 * @return MDRV_OK, MDRV_ERR_ARG (NULL), MDRV_ERR_TIMEOUT (channel disable
 *         timed out; claim/handle/clock are retained, no callback emitted yet).
 * @note task-safe, not ISR-safe.
 */
MDRV_NODISCARD mdrv_status_t mdrv_dma_deinit(mdrv_dma_t *d);

/**
 * @brief Start an asynchronous DMA transfer.
 *
 * For TX the memory range is cache-cleaned before the channel is enabled; for
 * RX the range is cache-invalidated when the transfer completes, before the
 * callback runs. The buffer must remain valid until the callback fires.
 *
 * @param d           Initialised handle.
 * @param dir         Transfer direction.
 * @param mem         Memory buffer (must be valid for DMA: see mdrv_dma_buf_check).
 * @param periph_addr Peripheral data register address (memory source for MEM2MEM).
 * @param count       Number of items (of the configured width); must be > 0.
 * @return MDRV_OK, MDRV_ERR_ARG (NULL/bad buffer/count 0), MDRV_ERR_STATE,
 *         MDRV_ERR_BUSY (transfer already active), MDRV_ERR_UNSUPPORTED,
 *         MDRV_ERR_TIMEOUT (channel did not become idle within the bounded
 *         internal wait before reprogramming; the channel is not restarted).
 * @note Rejection precedence before touching hardware: ARG, STATE, BUSY and
 *       UNSUPPORTED leave the handle and any in-flight transfer completely
 *       unchanged (a BUSY start never disturbs the active transfer). Only a
 *       request that passes those checks may program the channel; before
 *       programming, EN is awaited bounded and the channel is never
 *       reprogrammed while active. If the hardware start itself fails for
 *       that non-busy handle, the failed attempt is rolled back to idle with
 *       no terminal callback; if EN cannot be cleared (stuck), MDRV_ERR_TIMEOUT
 *       is returned and the handle is NOT reported idle: the channel remains
 *       claimed, the clock is retained, and the borrowed buffer must stay
 *       valid until a later abort/deinit retry observes EN=0 and delivers
 *       ABORTED exactly once.
 * @note task-safe, not ISR-safe. Exactly one terminal callback is emitted per
 *       accepted active async transfer; no callback is emitted for rejected
 *       starts (ARG/STATE/BUSY/UNSUPPORTED), failed init/start rollback,
 *       blocking operations, zero-length transfers or idle abort. Starting a
 *       new transfer from inside the callback is not supported.
 */
MDRV_NODISCARD mdrv_status_t mdrv_dma_start(mdrv_dma_t *d, mdrv_dma_dir_t dir, const void *mem,
                                            uint32_t periph_addr, size_t count);

/**
 * @brief Block until the active transfer completes.
 *
 * @param d          Handle.
 * @param timeout_ms 0 = non-blocking check; MDRV_TIMEOUT_FOREVER = wait forever.
 * @return MDRV_OK, MDRV_ERR_ARG, MDRV_ERR_STATE, MDRV_ERR_TIMEOUT, MDRV_ERR_DMA.
 * @note task-safe, not ISR-safe.
 */
MDRV_NODISCARD mdrv_status_t mdrv_dma_wait(mdrv_dma_t *d, uint32_t timeout_ms);

/**
 * @brief Abort the active transfer.
 *
 * Disables the channel following the RM sequence, clears flags and emits
 * MDRV_EVENT_ABORTED once synchronously from the calling task context with
 * handle interrupts masked (documented exception to the ISR-context rule) if a
 * transfer was active and EN has cleared. Calling it while idle returns
 * MDRV_OK with no callback. A successful abort stops the transfer but keeps
 * the handle initialised and the owner slot/controller clock claimed so the
 * handle can be reused or deinitialised later; only a successful
 * mdrv_dma_deinit() releases the claim and clears the handle. If EN does not
 * clear within the bounded internal wait, the call returns MDRV_ERR_TIMEOUT
 * without emitting ABORTED: the transfer stays marked active/stuck, the claim
 * and clock are retained, the borrowed buffer must remain valid, and a later
 * abort/deinit retries the bounded stop. When the retry observes EN=0 it
 * clears flags, emits ABORTED exactly once for the accepted active transfer
 * and releases the buffer for reuse; a successful abort retry then keeps the
 * handle initialised and the slot/clock claimed, while a successful deinit
 * retry releases the slot (gating the clock if last owner) and clears the
 * handle. No callback is emitted before EN=0 is observed or for blocking
 * operations, failed init/start rollback or idle abort.
 *
 * @param d Handle.
 * @return MDRV_OK, MDRV_ERR_ARG, MDRV_ERR_STATE, MDRV_ERR_TIMEOUT (channel
 *         EN did not clear within the bounded internal wait; handle stays
 *         initialised and claimed, no callback emitted yet).
 * @note task-safe, not ISR-safe, not reentrant.
 */
MDRV_NODISCARD mdrv_status_t mdrv_dma_abort(mdrv_dma_t *d);

/**
 * @brief Query whether a transfer is currently active.
 *
 * @param d Handle.
 * @return `true` if a transfer is active, including while the channel is
 *         stuck (EN still set after a timed-out abort/deinit); `false` when
 *         idle/initialised or uninitialised.
 * @note ISR-safe, task-safe.
 */
bool mdrv_dma_is_busy(const mdrv_dma_t *d);

/**
 * @brief Check that a buffer is usable for DMA on this board.
 *
 * Rule (delegated to `board_dma_addr_ok`):
 * - F1/F4: any range inside on-chip SRAM is accepted; no alignment rule.
 * - H743: the range must be 32-byte aligned and lie in AXI SRAM or D2
 *   SRAM1/2/3. DTCM, ITCM and SRAM4 are rejected for DMA1/DMA2.
 * `.dma_buffer` (`MDRV_DMA_BUFFER`) is the recommended region; any SRAM range
 * that passes the board rule is accepted, not only `.dma_buffer`.
 *
 * @param addr Start address.
 * @param len  Length in bytes (must be > 0).
 * @return MDRV_OK or MDRV_ERR_ARG (NULL, zero length, address wrap, or the
 *         range is not DMA-reachable/aligned per the board rule).
 * @note ISR-safe, task-safe, reentrant.
 */
MDRV_NODISCARD mdrv_status_t mdrv_dma_buf_check(const void *addr, size_t len);

/**
 * @brief Clean the D-cache for a TX buffer before starting DMA.
 *
 * No-op on F1/F4. On H7 cleans the 32-byte cache lines covering the range
 * (the range may be unaligned and may lie in any SRAM; calling it on a
 * non-cacheable `.dma_buffer` range is harmless and allowed).
 *
 * @param addr Start address (may be unaligned; rounded down to a cache line).
 * @param len  Length in bytes.
 * @note ISR-safe, task-safe, reentrant.
 */
void mdrv_dma_cache_clean(const void *addr, size_t len);

/**
 * @brief Invalidate the D-cache for an RX buffer after DMA completes.
 *
 * No-op on F1/F4. On H7 invalidates the 32-byte cache lines covering the range
 * (the range may be unaligned and may lie in any SRAM; calling it on a
 * non-cacheable `.dma_buffer` range is harmless and allowed).
 *
 * @param addr Start address (may be unaligned; rounded down to a cache line).
 * @param len  Length in bytes.
 * @note ISR-safe, task-safe, reentrant.
 */
void mdrv_dma_cache_invalidate(const void *addr, size_t len);

MDRV_EXTERN_C_END

#endif /* MDRV_DMA_H */
