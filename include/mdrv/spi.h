/**
 * @file mdrv/spi.h
 * @brief SPI master public API with bus/device split (ADR-0005).
 *
 * A bus handle (@ref mdrv_spi_bus_t) owns the SPI peripheral configuration:
 * mode, frame size, bit order, clock limit and transfer engine. A device
 * (@ref mdrv_spi_device_t) is a small descriptor attached to a bus: chip
 * select hook, per-device maximum clock and mode. Changing device does not
 * re-initialise the bus when the device's mode/clock fit the bus settings.
 */
#ifndef MDRV_SPI_H
#define MDRV_SPI_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "mdrv/caps.h"
#include "mdrv/compiler.h"
#include "mdrv/dma.h"
#include "mdrv/status.h"
#include "mdrv/types.h"

MDRV_EXTERN_C_BEGIN

/** @brief Opaque caller-owned SPI bus handle. */
typedef struct mdrv_spi_bus {
    mdrv_priv_word_t priv[40]; /**< Reserved storage; do not access directly. */
} mdrv_spi_bus_t;

/** @brief SPI clock polarity and phase (mode 0..3). */
typedef enum {
    MDRV_SPI_MODE_0 = 0, /**< CPOL=0, CPHA=0. */
    MDRV_SPI_MODE_1 = 1, /**< CPOL=0, CPHA=1. */
    MDRV_SPI_MODE_2 = 2, /**< CPOL=1, CPHA=0. */
    MDRV_SPI_MODE_3 = 3  /**< CPOL=1, CPHA=1. */
} mdrv_spi_mode_t;

/** @brief SPI shift order. */
typedef enum {
    MDRV_SPI_MSB_FIRST = 0, /**< Most significant bit first (default). */
    MDRV_SPI_LSB_FIRST = 1  /**< Least significant bit first. */
} mdrv_spi_bit_order_t;

/** @brief SPI completion callback (ISR context). */
typedef void (*mdrv_spi_cb_t)(mdrv_spi_bus_t *bus, mdrv_xfer_event_t ev, mdrv_status_t st,
                              void *ctx);

/** @brief SPI bus configuration (peripheral-level, copied by mdrv_spi_bus_init). */
typedef struct {
    mdrv_spi_mode_t mode;          /**< CPOL/CPHA. */
    mdrv_spi_bit_order_t bit_order;/**< MSB or LSB first. */
    uint8_t frame_bits;            /**< 8 or 16 (4..16 on H7). */
    uint32_t max_sck_hz;           /**< Maximum SCK frequency; 0 is invalid. */
    mdrv_xfer_mode_t mode_xfer;    /**< Transfer engine: POLL, IRQ or DMA. */
    mdrv_dma_t *tx_dma;            /**< Required when mode_xfer == MDRV_XFER_DMA. */
    mdrv_dma_t *rx_dma;            /**< Required when mode_xfer == MDRV_XFER_DMA. */
    mdrv_spi_cb_t cb;              /**< Completion callback in ISR context; may be NULL. */
    void *cb_ctx;                  /**< Opaque pointer passed to @c cb. */
} mdrv_spi_bus_config_t;

/** @brief Default bus configuration: mode 0, MSB first, 8-bit, 1 MHz, polling. */
#ifdef __cplusplus
#define MDRV_SPI_BUS_CONFIG_DEFAULT                                                            \
    {                                                                                          \
        MDRV_SPI_MODE_0, MDRV_SPI_MSB_FIRST, 8U, 1000000U, MDRV_XFER_POLL, nullptr, nullptr,   \
            nullptr, nullptr                                                                   \
    }
#else
#define MDRV_SPI_BUS_CONFIG_DEFAULT                                                            \
    {                                                                                          \
        .mode = MDRV_SPI_MODE_0, .bit_order = MDRV_SPI_MSB_FIRST, .frame_bits = 8U,            \
        .max_sck_hz = 1000000U, .mode_xfer = MDRV_XFER_POLL, .tx_dma = NULL, .rx_dma = NULL,   \
        .cb = NULL, .cb_ctx = NULL                                                             \
    }
#endif

/**
 * @brief Chip-select hook. `assert` true pulls CS low (selects the device).
 *
 * POLL transfers call it in task context. IRQ/DMA transfers call it from the
 * task at start and from the ISR at completion, error or abort, so the hook
 * must be ISR-safe when the bus uses IRQ/DMA.
 */
typedef void (*mdrv_spi_cs_hook_t)(mdrv_spi_bus_t *bus, bool assert, void *ctx);

/** @brief SPI device descriptor: one per chip on the bus. */
typedef struct {
    mdrv_spi_mode_t mode;          /**< Required device mode. */
    mdrv_spi_bit_order_t bit_order;/**< Required bit order. */
    uint32_t max_sck_hz;           /**< Device maximum SCK; 0 = use bus limit. */
    mdrv_spi_cs_hook_t cs;         /**< CS hook; may be NULL if CS is tied low. */
    void *cs_ctx;                  /**< Opaque pointer passed to @c cs. */
} mdrv_spi_device_t;

/** @brief Default device: mode 0, MSB first, bus clock limit, no CS hook. */
#ifdef __cplusplus
#define MDRV_SPI_DEVICE_DEFAULT { MDRV_SPI_MODE_0, MDRV_SPI_MSB_FIRST, 0U, nullptr, nullptr }
#else
#define MDRV_SPI_DEVICE_DEFAULT                                                                \
    {                                                                                          \
        .mode = MDRV_SPI_MODE_0, .bit_order = MDRV_SPI_MSB_FIRST, .max_sck_hz = 0U,            \
        .cs = NULL, .cs_ctx = NULL                                                             \
    }
#endif

/**
 * @brief Initialise an SPI bus (peripheral registers, pins via board_pinmux).
 *
 * @param bus Caller-owned handle.
 * @param id  SPI instance (must exist on the selected family per caps.h).
 * @param cfg Bus configuration (copied).
 * @return MDRV_OK, MDRV_ERR_ARG (NULL, bad frame size, infeasible clock),
 *         MDRV_ERR_STATE (already initialised), MDRV_ERR_UNSUPPORTED,
 *         MDRV_ERR_BUSY (DMA channel busy).
 * @note task-safe, not ISR-safe.
 */
MDRV_NODISCARD mdrv_status_t mdrv_spi_bus_init(mdrv_spi_bus_t *bus, mdrv_spi_id_t id,
                                               const mdrv_spi_bus_config_t *cfg);

/**
 * @brief De-initialise the bus, aborting any active transfer (callback ABORTED).
 *
 * If a transfer is active it is stopped and ABORTED is emitted once, but only
 * after the hardware is quiesced (CS released, flags cleared, bounded stop).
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
MDRV_NODISCARD mdrv_status_t mdrv_spi_bus_deinit(mdrv_spi_bus_t *bus);

/**
 * @brief Blocking full-duplex transfer.
 *
 * `len` is always a byte count. With 16-bit frames `len` must be even (else
 * MDRV_ERR_ARG). Frame sizes other than 8 and 16 are MDRV_ERR_UNSUPPORTED in
 * v0.1. CS is asserted before the first frame and always released before the
 * function returns (also on timeout/error). Blocking transfers never invoke the
 * user callback and leave the bus idle on return; timeout_ms == 0 performs one
 * non-blocking check and returns TIMEOUT if incomplete.
 *
 * @param bus        Initialised bus.
 * @param dev        Device descriptor (CS asserted around the transfer).
 * @param tx         Bytes to transmit; NULL sends dummy frames.
 * @param rx         Bytes received; NULL discards.
 * @param len        Number of bytes; 0 returns MDRV_OK without touching hardware.
 * @param timeout_ms 0 = non-blocking; MDRV_TIMEOUT_FOREVER = wait forever.
 * @return MDRV_OK, MDRV_ERR_ARG, MDRV_ERR_STATE, MDRV_ERR_BUSY,
 *         MDRV_ERR_UNSUPPORTED, MDRV_ERR_TIMEOUT, MDRV_ERR_OVERRUN, MDRV_ERR_DMA.
 * @note task-safe, not ISR-safe.
 */
MDRV_NODISCARD mdrv_status_t mdrv_spi_transfer(mdrv_spi_bus_t *bus,
                                               const mdrv_spi_device_t *dev, const uint8_t *tx,
                                               uint8_t *rx, size_t len, uint32_t timeout_ms);

/**
 * @brief Start an asynchronous full-duplex transfer.
 *
 * CS is asserted before the first frame and released in the terminal callback
 * path (including error and abort). Buffers are borrowed until then.
 *
 * @param bus Initialised bus.
 * @param dev Device descriptor (must outlive the transfer).
 * @param tx  Transmit buffer or NULL for dummy frames.
 * @param rx  Receive buffer or NULL to discard.
 * @param len Number of bytes; 0 returns MDRV_OK and emits no callback.
 * @return MDRV_OK, MDRV_ERR_ARG, MDRV_ERR_STATE, MDRV_ERR_BUSY,
 *         MDRV_ERR_UNSUPPORTED (POLL mode).
 * @note task-safe, not ISR-safe. Starting a new transfer from inside the
 *       completion callback is not supported.
 */
MDRV_NODISCARD mdrv_status_t mdrv_spi_transfer_async(mdrv_spi_bus_t *bus,
                                                     const mdrv_spi_device_t *dev,
                                                     const uint8_t *tx, uint8_t *rx, size_t len);

/**
 * @brief Abort the active asynchronous transfer.
 *
 * Stops the hardware, releases CS, clears flags and emits MDRV_EVENT_ABORTED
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
MDRV_NODISCARD mdrv_status_t mdrv_spi_abort(mdrv_spi_bus_t *bus);

/**
 * @brief Query whether an async transfer is active.
 *
 * @param bus Handle.
 * @return `true` if busy.
 * @note ISR-safe, task-safe, reentrant.
 */
bool mdrv_spi_is_busy(const mdrv_spi_bus_t *bus);

MDRV_EXTERN_C_END

#endif /* MDRV_SPI_H */
