/* uart_internal.h - private helpers shared within src/uart/uart.c (portable driver).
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
#define F_TX_ACTIVE (1UL << 0U)
#define F_RX_ACTIVE (1UL << 1U)
#define F_RING_ON   (1UL << 2U)
#define F_TX_USER   (1UL << 3U)
#define F_RX_USER   (1UL << 4U)
#define F_TX_WAITTC (1UL << 5U)
#define F_TX_DMA    (1UL << 6U)
#define F_RX_DMA    (1UL << 7U)
#define F_ABORTING  (1UL << 8U)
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
static void uart_ps_load(const mdrv_uart_t *u, mdrv_uart_port_state_t *ps) {
    (void)memcpy(ps, (const void *)((const uint8_t *)u->priv + offsetof(uart_state_t, ps)),
                 sizeof(*ps));
}


static void uget(const mdrv_uart_t *u, uart_state_t *s, mdrv_crit_key_t *key) {
    *key = mdrv_crit_lock();
    (void)memcpy(s, u->priv, sizeof(*s));
}

static void uput(mdrv_uart_t *u, const uart_state_t *s, mdrv_crit_key_t key) {
    (void)memcpy(u->priv, s, sizeof(*s));
    mdrv_crit_unlock(key);
}

static bool ring_op(uart_state_t *s, uint8_t *b, bool push) {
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
static mdrv_status_t pstat_status(uint32_t p) {
    if ((p & MDRV_UART_PSTAT_ORE) != 0U) {
        return MDRV_ERR_OVERRUN;
    }
    if ((p & MDRV_UART_PSTAT_FE) != 0U) {
        return MDRV_ERR_FRAMING;
    }
    return ((p & MDRV_UART_PSTAT_PE) != 0U) ? MDRV_ERR_PARITY : MDRV_OK;
}

static bool deadline_passed(mdrv_timeout_t deadline, uint32_t timeout_ms) {
    return (timeout_ms != MDRV_TIMEOUT_FOREVER) &&
           mdrv_timeout_expired(mdrv_tick_now_ms(), deadline);
}

/* ------------------------------------------------------------------ Public */
/* Mark direction idle and invoke the user callback once (outside the lock). */
static inline void uart_complete(mdrv_uart_t *u, bool tx, mdrv_status_t status, mdrv_xfer_event_t ev) {
    uart_state_t s;
    mdrv_crit_key_t key;
    uget(u, &s, &key);
    uint32_t mask = tx ? (F_TX_ACTIVE | F_TX_USER | F_TX_WAITTC | F_TX_DMA)
                       : (F_RX_ACTIVE | F_RX_USER | F_RX_DMA);
    bool user = (s.flags & (tx ? F_TX_USER : F_RX_USER)) != 0U;
    s.flags &= ~mask;
    if (tx) {
        s.txst = status;
    } else {
        s.rxst = status;
    }
    mdrv_uart_cb_t cb = user ? s.cb : NULL;
    void *ctx = s.ctx;
    uput(u, &s, key);
    if (cb != NULL) {
        cb(u, ev, status, ctx);
    }
}

static inline void uart_set_stop(uart_state_t *s, bool tx) {
    if (tx) {
        s->flags &= ~(uint32_t)(F_TX_ACTIVE | F_TX_USER | F_TX_WAITTC | F_TX_DMA);
        mdrv_uart_port_tx_irq_set(&s->ps, false, false);
    } else {
        s->flags &= ~(uint32_t)(F_RX_ACTIVE | F_RX_USER | F_RX_DMA);
        mdrv_uart_port_rx_irq_set(&s->ps, false, false);
    }
}

/* Stop a direction without callback: mask sources, abort bound DMA. */
static inline void uart_force_stop(mdrv_uart_t *u, bool tx) {
    uart_state_t s;
    mdrv_crit_key_t key;
    uget(u, &s, &key);
    mdrv_dma_t *dma = tx ? s.txdma : s.rxdma;
    bool dma_used = (s.flags & (tx ? F_TX_DMA : F_RX_DMA)) != 0U;
    s.flags |= F_ABORTING;
    uart_set_stop(&s, tx);
    mdrv_uart_port_dma_set(&s.ps, false, false);
    uput(u, &s, key);
#if MDRV_ENABLE_DMA
    if (dma_used && (dma != NULL)) {
        mdrv_status_t ast = mdrv_dma_abort(dma);
        (void)ast;
    }
#else
    (void)dma;
#endif
    uget(u, &s, &key);
    s.flags &= ~(uint32_t)F_ABORTING;
    uput(u, &s, key);
}

/* --------------------------------------------------------------------- TX */
static inline void tx_isr(mdrv_uart_t *u) {
    uart_state_t s;
    mdrv_crit_key_t key;
    uget(u, &s, &key);
    if ((s.flags & (F_TX_ACTIVE | F_TX_DMA)) == F_TX_ACTIVE) {
        while ((s.txpos < s.txlen) &&
               ((mdrv_uart_port_status(&s.ps) & MDRV_UART_PSTAT_TXE) != 0U)) {
            mdrv_uart_port_tx_put(&s.ps, (uint32_t)s.txbuf[s.txpos]);
            s.txpos++;
        }
        if (s.txpos >= s.txlen) {
            s.flags &= ~(uint32_t)F_TX_ACTIVE;
            s.flags |= F_TX_WAITTC;
            mdrv_uart_port_tx_irq_set(&s.ps, false, true);
        }
    }
    bool done = ((s.flags & F_TX_WAITTC) != 0U) &&
                ((mdrv_uart_port_status(&s.ps) & MDRV_UART_PSTAT_TC) != 0U);
    if (done) {
        mdrv_uart_port_tx_irq_set(&s.ps, false, false);
        mdrv_uart_port_irq_enable(&s.ps, false);
    }
    uput(u, &s, key);
    if (done) {
        uart_complete(u, true, MDRV_OK, MDRV_EVENT_COMPLETE);
    }
}

static inline void tx_start_irq(mdrv_uart_t *u, const uint8_t *buf, size_t len, bool async) {
    uart_state_t s;
    mdrv_crit_key_t key;
    uget(u, &s, &key);
    s.txbuf = buf;
    s.txlen = len;
    s.txpos = 0U;
    s.txst = MDRV_OK;
    s.flags |= F_TX_ACTIVE;
    s.flags &= ~(uint32_t)(F_TX_WAITTC | F_TX_DMA);
    s.flags = async ? (s.flags | F_TX_USER) : (s.flags & ~(uint32_t)F_TX_USER);
    mdrv_uart_port_irq_enable(&s.ps, true);
    mdrv_uart_port_tx_irq_set(&s.ps, true, false);
    uput(u, &s, key);
}

#if MDRV_ENABLE_DMA
static inline void tx_dma_cb(mdrv_dma_t *d, mdrv_xfer_event_t ev, mdrv_status_t st, void *ctx);

static inline void tx_dma_done(mdrv_uart_t *u) {
    uart_state_t s;
    mdrv_crit_key_t key;
    uget(u, &s, &key);
    if ((s.flags & (F_TX_ACTIVE | F_TX_DMA)) != (F_TX_ACTIVE | F_TX_DMA)) {
        mdrv_crit_unlock(key);
        return;
    }
    mdrv_uart_port_dma_set(&s.ps, false, false);
    s.flags &= ~(uint32_t)F_TX_DMA;
    s.flags |= F_TX_WAITTC;
    bool done = (mdrv_uart_port_status(&s.ps) & MDRV_UART_PSTAT_TC) != 0U;
    if (!done) {
        mdrv_uart_port_irq_enable(&s.ps, true);
        mdrv_uart_port_tx_irq_set(&s.ps, false, true);
    }
    uput(u, &s, key);
    if (done) {
        uart_complete(u, true, MDRV_OK, MDRV_EVENT_COMPLETE);
    }
}

static inline void tx_dma_cb(mdrv_dma_t *d, mdrv_xfer_event_t ev, mdrv_status_t st, void *ctx) {
    mdrv_uart_t *u = (mdrv_uart_t *)ctx;
    uart_state_t s;
    mdrv_crit_key_t key;
    (void)d;
    uget(u, &s, &key);
    bool aborting = (s.flags & F_ABORTING) != 0U;
    mdrv_crit_unlock(key);
    if (aborting) {
        return; /* abort/deinit drives the ABORTED completion */
    }
    if (ev == MDRV_EVENT_COMPLETE) {
        tx_dma_done(u);
        return;
    }
    mdrv_uart_port_state_t lps;
    uart_ps_load(u, &lps);
    mdrv_uart_port_tx_irq_set(&lps, false, false);
    uart_complete(u, true, (st != MDRV_OK) ? st : MDRV_ERR_DMA, MDRV_EVENT_ERROR);
}
#endif

static inline mdrv_status_t tx_start_dma(mdrv_uart_t *u, const uint8_t *buf, size_t len, bool async) {
#if MDRV_ENABLE_DMA
    uart_state_t s;
    mdrv_crit_key_t key;
    uget(u, &s, &key);
    mdrv_dma_t *dma = s.txdma;
    s.txst = MDRV_OK;
    s.flags |= (F_TX_ACTIVE | F_TX_DMA);
    s.flags &= ~(uint32_t)F_TX_WAITTC;
    s.flags = async ? (s.flags | F_TX_USER) : (s.flags & ~(uint32_t)F_TX_USER);
    mdrv_uart_port_dma_set(&s.ps, true, false);
    mdrv_dma_transfer_t tr = {MDRV_DMA_MEM2PERIPH, buf,
                              mdrv_uart_port_dma_addr(&s.ps, MDRV_DIR_TX), len, tx_dma_cb, u};
    uput(u, &s, key);
    mdrv_status_t st = mdrv_dma_start_with_cb(dma, &tr);
    if (st != MDRV_OK) {
        uget(u, &s, &key);
        uart_set_stop(&s, true);
        s.txst = st;
        mdrv_uart_port_dma_set(&s.ps, false, false);
        uput(u, &s, key);
    }
    return st;
#else
    (void)u;
    (void)buf;
    (void)len;
    (void)async;
    return MDRV_ERR_UNSUPPORTED;
#endif
}

/* --------------------------------------------------------------------- RX */
static inline mdrv_status_t rx_take(mdrv_uart_port_state_t *ps, uint8_t *out, bool *got) {
    uint32_t p = mdrv_uart_port_status(ps);
    *got = false;
    if ((p & MDRV_UART_PSTAT_RXNE) != 0U) {
        *out = (uint8_t)(mdrv_uart_port_rx_get(ps) & 0xFFU);
        *got = true;
    }
    if ((p & ERR_MASK) != 0U) {
        mdrv_uart_port_clear_flags(ps, ERR_MASK);
    }
    return pstat_status(p);
}

static inline bool rx_byte_active(uart_state_t *s, uint8_t byte) {
    if (s->rxpos < s->rxlen) {
        s->rxbuf[s->rxpos] = byte;
        s->rxpos++;
    }
    if (s->rxpos >= s->rxlen) {
        bool user = (s->flags & F_RX_USER) != 0U;
        s->rxst = MDRV_OK;
        s->flags &= ~(uint32_t)(F_RX_ACTIVE | F_RX_USER | F_RX_DMA);
        return user;
    }
    return false;
}

/* One received byte through the ISR state machine; returns event to emit. */
static inline bool rx_byte(uart_state_t *s, uint8_t byte, mdrv_status_t st, mdrv_xfer_event_t *ev,
                    mdrv_status_t *out_st) {
    bool active = (s->flags & F_RX_ACTIVE) != 0U;
    bool dma = (s->flags & F_RX_DMA) != 0U;
    bool ring = (s->flags & F_RING_ON) != 0U;
    bool user_pending = (s->flags & F_RX_USER) != 0U;
    *ev = MDRV_EVENT_ERROR;
    *out_st = st;
    if (st != MDRV_OK) {
        if (active && !dma) {
            /* Byte is delivered to the caller buffer; the error terminates the
             * read with MDRV_EVENT_ERROR once if a user callback is pending. */
            (void)rx_byte_active(s, byte);
            return user_pending;
        }
        return ring; /* ring mode: drop error byte, report to callback */
    }
    if (active && !dma) {
        if (rx_byte_active(s, byte)) {
            *ev = MDRV_EVENT_COMPLETE;
            *out_st = MDRV_OK;
            return true;
        }
        return false;
    }
    if (ring && !active && !ring_op(s, &byte, true)) {
        *out_st = MDRV_ERR_OVERRUN;
        return true;
    }
    return false;
}

static inline void rx_isr(mdrv_uart_t *u) {
    for (uint32_t guard = 0U; guard < 16U; guard++) {
        uart_state_t s;
        uint8_t byte = 0U;
        bool got = false;
        mdrv_xfer_event_t ev = MDRV_EVENT_ERROR;
        mdrv_status_t ost = MDRV_OK;
        mdrv_crit_key_t key;
        uget(u, &s, &key);
        mdrv_status_t st = rx_take(&s.ps, &byte, &got);
        if (!got) {
            mdrv_crit_unlock(key);
            return;
        }
        bool emit = rx_byte(&s, byte, st, &ev, &ost);
        mdrv_uart_cb_t cb = emit ? s.cb : NULL;
        void *ctx = s.ctx;
        uput(u, &s, key);
        if (cb != NULL) {
            cb(u, ev, ost, ctx);
        }
        if (st != MDRV_OK) {
            return; /* one error byte per ISR entry; others stay queued */
        }
    }
}

static inline void rx_start_irq(mdrv_uart_t *u, uint8_t *buf, size_t len, bool async) {
    uart_state_t s;
    mdrv_crit_key_t key;
    uget(u, &s, &key);
    size_t pos = 0U;
    uint8_t b = 0U;
    while (!async && ((s.flags & F_RING_ON) != 0U) && (pos < len) && ring_op(&s, &b, false)) {
        buf[pos] = b;
        pos++;
    }
    s.rxbuf = buf;
    s.rxlen = len;
    s.rxpos = pos;
    s.rxst = MDRV_OK;
    if (pos >= len) {
        s.flags &= ~(uint32_t)(F_RX_ACTIVE | F_RX_USER | F_RX_DMA);
    } else {
        s.flags |= F_RX_ACTIVE;
        s.flags &= ~(uint32_t)F_RX_DMA;
        s.flags = async ? (s.flags | F_RX_USER) : (s.flags & ~(uint32_t)F_RX_USER);
        mdrv_uart_port_irq_enable(&s.ps, true);
        mdrv_uart_port_rx_irq_set(&s.ps, true, true);
    }
    uput(u, &s, key);
}

#if MDRV_ENABLE_DMA
static inline void rx_dma_cb(mdrv_dma_t *d, mdrv_xfer_event_t ev, mdrv_status_t st, void *ctx) {
    mdrv_uart_t *u = (mdrv_uart_t *)ctx;
    uart_state_t s;
    mdrv_crit_key_t key;
    (void)d;
    uget(u, &s, &key);
    bool aborting = (s.flags & F_ABORTING) != 0U;
    mdrv_crit_unlock(key);
    if (aborting) {
        return;
    }
    mdrv_uart_port_state_t lps;
    uart_ps_load(u, &lps);
    mdrv_uart_port_dma_set(&lps, false, false);
    bool ok = (ev == MDRV_EVENT_COMPLETE);
    uart_complete(u, false, ok ? MDRV_OK : ((st != MDRV_OK) ? st : MDRV_ERR_DMA),
                  ok ? MDRV_EVENT_COMPLETE : MDRV_EVENT_ERROR);
}
#endif

static inline mdrv_status_t rx_start_dma(mdrv_uart_t *u, uint8_t *buf, size_t len, bool async) {
#if MDRV_ENABLE_DMA
    uart_state_t s;
    mdrv_crit_key_t key;
    uget(u, &s, &key);
    mdrv_dma_t *dma = s.rxdma;
    s.rxst = MDRV_OK;
    s.flags |= (F_RX_ACTIVE | F_RX_DMA);
    s.flags = async ? (s.flags | F_RX_USER) : (s.flags & ~(uint32_t)F_RX_USER);
    mdrv_uart_port_dma_set(&s.ps, false, true);
    mdrv_dma_transfer_t tr = {MDRV_DMA_PERIPH2MEM, buf,
                              mdrv_uart_port_dma_addr(&s.ps, MDRV_DIR_RX), len, rx_dma_cb, u};
    uput(u, &s, key);
    mdrv_status_t st = mdrv_dma_start_with_cb(dma, &tr);
    if (st != MDRV_OK) {
        uget(u, &s, &key);
        uart_set_stop(&s, false);
        s.rxst = st;
        mdrv_uart_port_dma_set(&s.ps, false, false);
        uput(u, &s, key);
    }
    return st;
#else
    (void)u;
    (void)buf;
    (void)len;
    (void)async;
    return MDRV_ERR_UNSUPPORTED;
#endif
}

/* ---------------------------------------------------------- Blocking API */
static inline bool dir_active(const mdrv_uart_t *u, bool tx) {
    uart_state_t s;
    mdrv_crit_key_t key;
    uget(u, &s, &key);
    bool a = ((s.flags & (tx ? F_TX_ACTIVE : F_RX_ACTIVE)) != 0U);
    mdrv_crit_unlock(key);
    return a;
}

static inline mdrv_status_t dir_wait(mdrv_uart_t *u, bool tx, uint32_t timeout_ms) {
    mdrv_timeout_t deadline = mdrv_timeout_start(mdrv_tick_now_ms(), timeout_ms);
    for (;;) {
        if (!dir_active(u, tx)) {
            uart_state_t s;
            mdrv_crit_key_t key;
            uget(u, &s, &key);
            mdrv_status_t st = tx ? s.txst : s.rxst;
            mdrv_crit_unlock(key);
            return st;
        }
        if ((timeout_ms == 0U) || deadline_passed(deadline, timeout_ms)) {
            return MDRV_ERR_TIMEOUT;
        }
        mdrv_uart_port_state_t lps;
        uart_ps_load(u, &lps);
        mdrv_uart_port_wait_poll(&lps);
    }
}

static inline mdrv_status_t tx_poll(mdrv_uart_t *u, const uint8_t *buf, size_t len,
                             uint32_t timeout_ms) {
    mdrv_uart_port_state_t lps;
    mdrv_uart_port_state_t *ps = &lps;
    uart_ps_load(u, ps);
    mdrv_timeout_t deadline = mdrv_timeout_start(mdrv_tick_now_ms(), timeout_ms);
    size_t i = 0U;
    while (i < len) {
        if ((mdrv_uart_port_status(ps) & MDRV_UART_PSTAT_TXE) != 0U) {
            mdrv_uart_port_tx_put(ps, (uint32_t)buf[i]);
            i++;
        } else if ((timeout_ms == 0U) || deadline_passed(deadline, timeout_ms)) {
            return MDRV_ERR_TIMEOUT;
        }
    }
    while ((mdrv_uart_port_status(ps) & MDRV_UART_PSTAT_TC) == 0U) {
        if ((timeout_ms == 0U) || deadline_passed(deadline, timeout_ms)) {
            return MDRV_ERR_TIMEOUT;
        }
    }
    return MDRV_OK;
}

static inline mdrv_status_t rx_poll(mdrv_uart_t *u, uint8_t *buf, size_t len, uint32_t timeout_ms) {
    mdrv_uart_port_state_t lps;
    mdrv_uart_port_state_t *ps = &lps;
    uart_ps_load(u, ps);
    mdrv_timeout_t deadline = mdrv_timeout_start(mdrv_tick_now_ms(), timeout_ms);
    size_t got = 0U;
    while (got < len) {
        uint8_t byte = 0U;
        bool have = false;
        mdrv_status_t st = rx_take(ps, &byte, &have);
        if (have) {
            buf[got] = byte;
            got++;
            if (st != MDRV_OK) {
                return st;
            }
        } else if ((timeout_ms == 0U) || deadline_passed(deadline, timeout_ms)) {
            return MDRV_ERR_TIMEOUT;
        }
    }
    return MDRV_OK;
}

static inline mdrv_status_t uart_dir_check(mdrv_uart_t *u, bool tx, uint32_t *mode, bool *ring_on) {
    uart_state_t s;
    mdrv_crit_key_t key;
    uget(u, &s, &key);
    bool valid = (s.magic == U_MAGIC);
    bool busy = valid && ((s.flags & (tx ? F_TX_ACTIVE : F_RX_ACTIVE)) != 0U);
    *mode = tx ? s.txmode : s.rxmode;
    *ring_on = (s.flags & F_RING_ON) != 0U;
    mdrv_crit_unlock(key);
    if (!valid) {
        return MDRV_ERR_STATE;
    }
    return busy ? MDRV_ERR_BUSY : MDRV_OK;
}


#endif /* MDRV_UART_INTERNAL_H */
