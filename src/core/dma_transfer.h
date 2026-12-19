/**
 * @file core/dma_transfer.h
 * @brief Private per-transfer callback descriptor shared by DMA-backed drivers.
 *
 * The public v0.1 DMA API keeps one callback in mdrv_dma_config_t. A
 * peripheral driver such as UART binds a claimed mdrv_dma_t and needs its own
 * completion callback for each transfer without overwriting the user's
 * cfg.cb. This private header is the shared contract between src/dma/dma.c
 * (implementation) and src/uart/uart.c (caller); both include it instead of
 * duplicating prototypes in their *_port.h headers.
 *
 * This is an internal header under src/core/, not part of the public API.
 */
#ifndef MDRV_CORE_DMA_TRANSFER_H
#define MDRV_CORE_DMA_TRANSFER_H

#include "mdrv/caps.h"
#include "mdrv/dma.h"

MDRV_EXTERN_C_BEGIN

/** @brief Descriptor for one internal DMA transfer with its own callback. */
typedef struct {
    mdrv_dma_dir_t dir;     /**< Transfer direction (as mdrv_dma_start). */
    const void *mem;        /**< Memory buffer (valid for DMA). */
    uint32_t periph_addr;   /**< Peripheral data register address. */
    size_t count;           /**< Number of items (> 0). */
    mdrv_dma_cb_t cb;       /**< Per-transfer terminal callback; may be NULL. */
    void *ctx;              /**< Context passed to @p cb. */
} mdrv_dma_transfer_t;

/**
 * @brief Start a DMA transfer with a per-transfer completion callback.
 *
 * Internal driver entry point implemented in src/dma/dma.c. It applies the
 * same handle validation/state rules as the public mdrv_dma_start(), but the
 * transfer uses @p transfer->cb / @p transfer->ctx instead of the callback
 * configured in the handle's mdrv_dma_config_t. The caller's configuration
 * callback is not overwritten.
 *
 * Descriptor lifetime: the implementation copies the fields of @p transfer
 * into the handle before returning, so the descriptor itself (for example a
 * stack temporary in the caller) need not outlive this call. Only the memory
 * buffer @p transfer->mem (borrowed data) and the @p transfer->ctx pointer
 * passed to the terminal callback must remain valid until the terminal event
 * is delivered. If a stop/abort times out with the channel still enabled
 * (EN stuck), the hardware may still access the buffer: keep the buffer and
 * ctx valid until a later bounded retry observes EN=0 and delivers ABORTED
 * exactly once (or the transfer completes normally with its terminal
 * callback). Never release or signal buffer reuse before EN=0 is observed.
 * The buffer must satisfy the public DMA buffer rules (mdrv_dma_buf_check):
 * the implementation applies the same buffer/cache validation as
 * mdrv_dma_start().
 *
 * @param d        Initialised DMA handle.
 * @param transfer Transfer descriptor; must be non-NULL with count > 0.
 * @return MDRV_OK or the appropriate mdrv_status_t (ARG/STATE/BUSY/
 *         UNSUPPORTED/DMA as for mdrv_dma_start()).
 * @note Not part of the public API; do not expose through include/mdrv/.
 */
mdrv_status_t mdrv_dma_start_with_cb(mdrv_dma_t *d, const mdrv_dma_transfer_t *transfer);

/**
 * @brief Check that a DMA handle matches a UART's default TX/RX DMA route.
 *
 * Internal helper used by the UART driver when DMA is enabled
 * (MDRV_ENABLE_DMA): verifies that @p d is initialised and configured for
 * the default route of UART instance @p id in direction @p dir (the same
 * static route table as mdrv_dma_port_map_uart) and that its configured
 * width is 8-bit (UART data register items are bytes). On F1 the unused
 * @c request field is ignored.
 *
 * Checks in order: invalid inputs (NULL @p d, invalid/absent @p id or @p dir)
 * -> MDRV_ERR_ARG; uninitialised @p d -> MDRV_ERR_STATE; route or width
 * mismatch -> MDRV_ERR_ARG. Returns MDRV_OK when compatible.
 *
 * @param d   DMA handle to check.
 * @param id  UART instance id.
 * @param dir MDRV_DIR_TX or MDRV_DIR_RX.
 * @return MDRV_OK, MDRV_ERR_ARG or MDRV_ERR_STATE.
 * @note No side effects: no register access, no handle/owner/clock change and
 *       no callback. ISR-safe, task-safe, reentrant.
 * @note Not part of the public API; implemented in src/dma/dma.c.
 */
mdrv_status_t mdrv_dma_check_uart_route(mdrv_dma_t *d, mdrv_uart_id_t id, mdrv_dir_t dir);

MDRV_EXTERN_C_END

#endif /* MDRV_CORE_DMA_TRANSFER_H */
