/**
 * @file mdrv/can.h
 * @brief CAN 2.0A/B classic frame API (bxCAN on F1, FDCAN on H7).
 *
 * CAN is not available on STM32F411 (BlackPill): `MDRV_HAS_CAN` is 0 and the
 * instance enumerators are not declared, so any use is a compile-time error.
 * Runtime feature checks return @ref MDRV_ERR_UNSUPPORTED.
 */
#ifndef MDRV_CAN_H
#define MDRV_CAN_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "mdrv/caps.h"
#include "mdrv/compiler.h"
#include "mdrv/status.h"
#include "mdrv/types.h"

MDRV_EXTERN_C_BEGIN

/** @brief Opaque caller-owned CAN handle. */
typedef struct mdrv_can {
    mdrv_priv_word_t priv[56]; /**< Reserved storage; do not access directly. */
} mdrv_can_t;

/** @brief CAN operating mode. */
typedef enum {
    MDRV_CAN_MODE_NORMAL = 0,   /**< Normal bus operation. */
    MDRV_CAN_MODE_LOOPBACK = 1, /**< Internal loopback (no transceiver needed). */
    MDRV_CAN_MODE_SILENT = 2    /**< Listen-only / silent mode. */
} mdrv_can_mode_t;

/**
 * @brief CAN callback (ISR context).
 *
 * Events emitted: MDRV_EVENT_COMPLETE once per frame received by interrupt
 * (the frame is read with @ref mdrv_can_receive or a port queue), and
 * MDRV_EVENT_ERROR for bus-off / error-passive / error-warning notifications.
 * MDRV_EVENT_ABORTED is never emitted (there is no CAN abort).
 */
typedef void (*mdrv_can_cb_t)(mdrv_can_t *c, mdrv_xfer_event_t ev, mdrv_status_t st, void *ctx);

/** @brief A classic CAN 2.0 frame (11-bit or 29-bit identifier). */
typedef struct {
    uint32_t id;        /**< Identifier (11-bit or 29-bit per @c ext_id). */
    uint8_t dlc;        /**< Data length 0..8. */
    bool ext_id;        /**< true = 29-bit extended identifier. */
    bool rtr;           /**< true = remote transmission request (no data). */
    uint8_t data[8];    /**< Payload bytes 0..dlc-1. */
} mdrv_can_frame_t;

/** @brief Acceptance filter entry (one 32-bit mask + ID pair). */
typedef struct {
    uint32_t id;        /**< Identifier pattern. */
    uint32_t mask;      /**< Mask: 1 = compare bit, 0 = don't care. */
    bool ext_id;        /**< true = applies to 29-bit IDs. */
    bool rtr;           /**< true = applies to RTR frames. */
} mdrv_can_filter_t;

/** @brief CAN configuration (copied into the handle by mdrv_can_init). */
typedef struct {
    uint32_t bitrate;          /**< Nominal bitrate in bit/s; 0 is invalid. */
    uint32_t sample_point_permille; /**< Target sample point in 1/1000 (e.g. 875 = 87.5%). */
    mdrv_can_mode_t mode;      /**< Operating mode. */
    bool auto_bus_off;         /**< Automatic bus-off recovery (ABOM). */
    const mdrv_can_filter_t *filters; /**< Filter table; may be NULL when filter_count == 0. */
    size_t filter_count;       /**< Number of filter entries (0..max per family). */
    mdrv_can_cb_t cb;          /**< RX/TX/error callback in ISR context; may be NULL. */
    void *cb_ctx;              /**< Opaque pointer passed to @c cb. */
} mdrv_can_config_t;

/** @brief Default configuration: 500 kbit/s, 87.5% sample point, normal mode, no filter. */
#ifdef __cplusplus
#define MDRV_CAN_CONFIG_DEFAULT                                                                \
    { 500000U, 875U, MDRV_CAN_MODE_NORMAL, true, nullptr, 0U, nullptr, nullptr }
#else
#define MDRV_CAN_CONFIG_DEFAULT                                                                \
    {                                                                                          \
        .bitrate = 500000U, .sample_point_permille = 875U, .mode = MDRV_CAN_MODE_NORMAL,       \
        .auto_bus_off = true, .filters = NULL, .filter_count = 0U, .cb = NULL, .cb_ctx = NULL  \
    }
#endif

/**
 * @brief Initialise a CAN controller.
 *
 * @param c   Caller-owned handle.
 * @param id  CAN instance (only declared when MDRV_HAS_CAN == 1).
 * @param cfg Configuration (copied).
 * @return MDRV_OK, MDRV_ERR_ARG (NULL, infeasible bit timing, bad filters),
 *         MDRV_ERR_STATE, MDRV_ERR_UNSUPPORTED (CAN FD request, unavailable mode).
 * @note task-safe, not ISR-safe.
 */
MDRV_NODISCARD mdrv_status_t mdrv_can_init(mdrv_can_t *c, mdrv_can_id_t id,
                                           const mdrv_can_config_t *cfg);

/**
 * @brief Leave the bus, disable interrupts and clear the handle.
 *
 * @param c Handle.
 * @return MDRV_OK, MDRV_ERR_ARG.
 * @note task-safe, not ISR-safe. Idempotent.
 */
MDRV_NODISCARD mdrv_status_t mdrv_can_deinit(mdrv_can_t *c);

/**
 * @brief Queue a classic CAN frame for transmission.
 *
 * @param c     Initialised handle.
 * When the controller is bus-off the call returns MDRV_ERR_BUS immediately
 * (not TIMEOUT); the application must call @ref mdrv_can_recover unless
 * `auto_bus_off` is set.
 *
 * @param frame Frame to send.
 * @param timeout_ms 0 = non-blocking (return TIMEOUT if no mailbox is free);
 *        otherwise wait up to @p timeout_ms for a free mailbox.
 * @return MDRV_OK, MDRV_ERR_ARG (NULL, dlc > 8, bad id), MDRV_ERR_STATE,
 *         MDRV_ERR_BUSY, MDRV_ERR_TIMEOUT, MDRV_ERR_BUS, MDRV_ERR_UNSUPPORTED.
 * @note task-safe, not ISR-safe.
 */
MDRV_NODISCARD mdrv_status_t mdrv_can_send(mdrv_can_t *c, const mdrv_can_frame_t *frame,
                                           uint32_t timeout_ms);

/**
 * @brief Receive one frame (blocking up to timeout_ms).
 *
 * @param c          Initialised handle.
 * @param frame      Destination frame.
 * @param timeout_ms 0 = non-blocking check.
 * @return MDRV_OK, MDRV_ERR_ARG, MDRV_ERR_STATE, MDRV_ERR_TIMEOUT, MDRV_ERR_OVERRUN,
 *         MDRV_ERR_BUS.
 * @note task-safe, not ISR-safe.
 */
MDRV_NODISCARD mdrv_status_t mdrv_can_receive(mdrv_can_t *c, mdrv_can_frame_t *frame,
                                              uint32_t timeout_ms);

/**
 * @brief Return the controller to normal operation after bus-off.
 *
 * @param c Handle.
 * @return MDRV_OK, MDRV_ERR_ARG, MDRV_ERR_STATE, MDRV_ERR_BUS if recovery failed.
 * @note task-safe, not ISR-safe.
 */
MDRV_NODISCARD mdrv_status_t mdrv_can_recover(mdrv_can_t *c);

/**
 * @brief Query controller error state (bus-off / error-passive / warning).
 *
 * @param c        Handle.
 * @param bus_off  Optional out: `true` when bus-off (may be NULL).
 * @param passive  Optional out: `true` when error-passive (may be NULL).
 * @return MDRV_OK, MDRV_ERR_ARG, MDRV_ERR_STATE.
 * @note ISR-safe, task-safe.
 */
MDRV_NODISCARD mdrv_status_t mdrv_can_get_error_state(const mdrv_can_t *c, bool *bus_off,
                                                      bool *passive);

MDRV_EXTERN_C_END

#endif /* MDRV_CAN_H */
