/* uart_internal.h - private helpers shared within src/uart/ (portable driver).
 * Not a port contract: backends (src/port/<family>/uart_v*.c) never include it. */
#ifndef MDRV_UART_INTERNAL_H
#define MDRV_UART_INTERNAL_H

/* uart.c — portable USART/UART driver (poll, IRQ and DMA engines).
 * Register access lives in src/port/<family>/uart_v1.c (F1/F4) and uart_v2.c
 * (H7) behind uart_port.h. All transfer state lives in the caller-owned
 * mdrv_uart_t handle; the only shared mutable state is the BSP-owned owner
 * table in core/irq_bindings.h (boards/common/irq_bindings.c), updated under a
 * short mdrv_crit_lock(). */
#include "mdrv/uart.h"
#include <stddef.h>
#include <string.h>
#include "core/crit.h"
#include "core/dma_transfer.h"
#include "core/irq_bindings.h"
#include "core/timeout.h"
#include "mdrv/caps.h"
#include "uart/uart_port.h"

#define U_MAGIC 0x55415254UL /* "UART" */
#define UART_OWNER_SLOTS 8U  /* capacity of mdrv_uart_owners (ADR-0015) */

/* Direction state flags. A direction stays active (busy) from accepted start
 * until its terminal event; TX additionally stays active while waiting for
 * the true TC flag after the last byte/DMA transfer. */
#define F_TX_ACTIVE   (1UL << 0U)
#define F_RX_ACTIVE   (1UL << 1U)
#define F_RING_ON     (1UL << 2U)
#define F_TX_USER     (1UL << 3U) /* async user callback pending */
#define F_RX_USER     (1UL << 4U) /* async user callback pending */
#define F_TX_WAITTC   (1UL << 5U) /* bytes sent/DMA done; waiting TC */
#define F_TX_DMA      (1UL << 6U) /* TX DMA transfer in flight */
#define F_RX_DMA      (1UL << 7U) /* RX DMA transfer in flight */
#define F_TX_ABORTING (1UL << 8U) /* stop in progress: suppress TX callbacks */
#define F_RX_ABORTING (1UL << 9U) /* stop in progress: suppress RX callbacks */
#define F_TX_DMA_NOREQ (1UL << 10U) /* TX DMA start not accepted yet: request off */
#define F_RX_DMA_NOREQ (1UL << 11U) /* RX DMA start not accepted yet: request off */
#define ERR_MASK (MDRV_UART_PSTAT_PE | MDRV_UART_PSTAT_FE | MDRV_UART_PSTAT_NE | \
                  MDRV_UART_PSTAT_ORE)

typedef struct {
    uint32_t magic, flags, id, txmode, rxmode;
    const uint8_t *txbuf;
    size_t txlen, txpos;
    uint8_t *rxbuf;
    size_t rxlen, rxpos;
    uint8_t *ring;
    size_t ringsz, ringhead, ringtail, ringcnt;
    mdrv_uart_cb_t cb;
    void *ctx;
    mdrv_status_t txst, rxst;
    mdrv_dma_t *txdma, *rxdma;
    mdrv_uart_port_state_t ps;
} uart_state_t;

_Static_assert(sizeof(uart_state_t) <= sizeof(((mdrv_uart_t *)0)->priv),
               "UART private state exceeds mdrv_uart_t storage");

/* Strict-aliasing-safe access to the port state inside the handle: copy in/out
 * with memcpy instead of type-punning the uint32_t priv array. */
static inline void uart_ps_load(const mdrv_uart_t *u, mdrv_uart_port_state_t *ps) {
    (void)memcpy(ps, (const void *)((const uint8_t *)u->priv + offsetof(uart_state_t, ps)),
                 sizeof(*ps));
}

static inline void uget(const mdrv_uart_t *u, uart_state_t *s, mdrv_crit_key_t *key) {
    *key = mdrv_crit_lock();
    (void)memcpy(s, u->priv, sizeof(*s));
}

static inline void uput(mdrv_uart_t *u, const uart_state_t *s, mdrv_crit_key_t key) {
    (void)memcpy(u->priv, s, sizeof(*s));
    mdrv_crit_unlock(key);
}

static inline bool ring_op(uart_state_t *s, uint8_t *b, bool push) {
    if ((s->ringsz == 0U) || (push ? (s->ringcnt >= s->ringsz) : (s->ringcnt == 0U))) {
        return false;
    }
    if (push) {
        s->ring[s->ringhead] = *b;
        s->ringhead = (s->ringhead + 1U) % s->ringsz;
        s->ringcnt++;
    } else {
        *b = s->ring[s->ringtail];
        s->ringtail = (s->ringtail + 1U) % s->ringsz;
        s->ringcnt--;
    }
    return true;
}

/* Map error flags to status with priority ORE > FE > PE > OK. */
static inline mdrv_status_t pstat_status(uint32_t p) {
    if ((p & MDRV_UART_PSTAT_ORE) != 0U) {
        return MDRV_ERR_OVERRUN;
    }
    if ((p & MDRV_UART_PSTAT_FE) != 0U) {
        return MDRV_ERR_FRAMING;
    }
    return ((p & MDRV_UART_PSTAT_PE) != 0U) ? MDRV_ERR_PARITY : MDRV_OK;
}

static inline bool deadline_passed(mdrv_timeout_t deadline, uint32_t timeout_ms) {
    return (timeout_ms != MDRV_TIMEOUT_FOREVER) &&
           mdrv_timeout_expired(mdrv_tick_now_ms(), deadline);
}

/* Drive CR3.DMAT/DMAR from the current TX/RX DMA flags so changing one
 * direction never clobbers the request line of the opposite direction.
 * A DMA request is enabled only for an accepted transfer (NOREQ clear). */
static inline void uart_dma_req_sync(uart_state_t *s) {
    uint32_t txm = F_TX_ACTIVE | F_TX_DMA | F_TX_DMA_NOREQ;
    uint32_t rxm = F_RX_ACTIVE | F_RX_DMA | F_RX_DMA_NOREQ;
    bool tx = (s->flags & txm) == (F_TX_ACTIVE | F_TX_DMA);
    bool rx = (s->flags & rxm) == (F_RX_ACTIVE | F_RX_DMA);
    mdrv_uart_port_dma_set(&s->ps, tx, rx);
}

/* Terminate a direction and return whether an async user callback is pending.
 * The caller emits the terminal event outside the critical section. */
static inline bool tx_take_user(uart_state_t *s, mdrv_status_t status) {
    bool user = (s->flags & F_TX_USER) != 0U;
    s->flags &= ~(uint32_t)(F_TX_ACTIVE | F_TX_USER | F_TX_WAITTC | F_TX_DMA |
                             F_TX_ABORTING | F_TX_DMA_NOREQ);
    s->txst = status;
    s->txbuf = NULL;
    s->txlen = 0U;
    s->txpos = 0U;
    mdrv_uart_port_tx_irq_set(&s->ps, false, false);
    uart_dma_req_sync(s);
    return user;
}

static inline bool rx_take_user(uart_state_t *s, mdrv_status_t status) {
    bool user = (s->flags & F_RX_USER) != 0U;
    s->flags &= ~(uint32_t)(F_RX_ACTIVE | F_RX_USER | F_RX_DMA | F_RX_ABORTING |
                             F_RX_DMA_NOREQ);
    s->rxst = status;
    s->rxbuf = NULL;
    s->rxlen = 0U;
    s->rxpos = 0U;
    uart_dma_req_sync(s);
    return user;
}

#endif /* MDRV_UART_INTERNAL_H */
