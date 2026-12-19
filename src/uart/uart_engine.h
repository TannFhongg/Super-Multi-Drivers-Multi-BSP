/* uart_engine.h - TX/RX engine state machine for src/uart/uart.c.
 * Private header included only by uart.c; not a port contract. All state
 * transitions run under a short mdrv_crit_lock(); port register access inside
 * those sections is non-blocking and callbacks run only after unlock. */
#ifndef MDRV_UART_ENGINE_H
#define MDRV_UART_ENGINE_H

#include "uart/uart_internal.h"

/* --------------------------------------------------------------------- TX */
static inline void tx_isr(mdrv_uart_t *u) {
    uart_state_t s;
    mdrv_crit_key_t key;
    uget(u, &s, &key);
    if ((s.flags & (F_TX_ACTIVE | F_TX_ABORTING)) != F_TX_ACTIVE) {
        mdrv_crit_unlock(key);
        return;
    }
    if ((s.flags & (F_TX_WAITTC | F_TX_DMA)) == 0U) {
        while ((s.txpos < s.txlen) &&
               ((mdrv_uart_port_status(&s.ps) & MDRV_UART_PSTAT_TXE) != 0U)) {
            mdrv_uart_port_tx_put(&s.ps, (uint32_t)s.txbuf[s.txpos]);
            s.txpos++;
        }
        if (s.txpos >= s.txlen) {
            s.flags |= F_TX_WAITTC;
            mdrv_uart_port_tx_irq_set(&s.ps, false, true);
        }
    }
    bool done = ((s.flags & F_TX_WAITTC) != 0U) &&
                ((mdrv_uart_port_status(&s.ps) & MDRV_UART_PSTAT_TC) != 0U);
    mdrv_uart_cb_t cb = NULL;
    void *ctx = s.ctx;
    if (done && tx_take_user(&s, MDRV_OK)) {
        cb = s.cb;
    }
    uput(u, &s, key);
    if (cb != NULL) {
        cb(u, MDRV_EVENT_COMPLETE, MDRV_OK, ctx);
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
    s.flags &= ~(uint32_t)(F_TX_WAITTC | F_TX_DMA | F_TX_ABORTING);
    s.flags = async ? (s.flags | F_TX_USER) : (s.flags & ~(uint32_t)F_TX_USER);
    mdrv_uart_port_irq_enable(&s.ps, true);
    mdrv_uart_port_tx_irq_set(&s.ps, true, false);
    uart_dma_req_sync(&s);
    uput(u, &s, key);
}

static inline mdrv_status_t uart_dma_status(bool ok, mdrv_status_t st) {
    if (ok) {
        return MDRV_OK;
    }
    return (st != MDRV_OK) ? st : MDRV_ERR_DMA;
}

#if MDRV_ENABLE_DMA
static inline void tx_dma_cb(mdrv_dma_t *d, mdrv_xfer_event_t ev, mdrv_status_t st, void *ctx);

/* DMA transfer finished; keep TX busy until the true TC flag is observed.
 * Never re-enters the TXE path (F_TX_WAITTC is set and the buffer is cleared). */
static inline void tx_dma_complete(mdrv_uart_t *u) {
    uart_state_t s;
    mdrv_crit_key_t key;
    uget(u, &s, &key);
    if (((s.flags & F_TX_ABORTING) != 0U) ||
        ((s.flags & (F_TX_ACTIVE | F_TX_DMA)) != (F_TX_ACTIVE | F_TX_DMA))) {
        mdrv_crit_unlock(key);
        return;
    }
    s.flags &= ~(uint32_t)F_TX_DMA;
    s.flags |= F_TX_WAITTC;
    s.txbuf = NULL;
    s.txlen = 0U;
    s.txpos = 0U;
    uart_dma_req_sync(&s);
    if ((mdrv_uart_port_status(&s.ps) & MDRV_UART_PSTAT_TC) == 0U) {
        mdrv_uart_port_irq_enable(&s.ps, true);
        mdrv_uart_port_tx_irq_set(&s.ps, false, true);
        uput(u, &s, key);
        return;
    }
    mdrv_uart_cb_t cb = tx_take_user(&s, MDRV_OK) ? s.cb : NULL;
    void *c = s.ctx;
    uput(u, &s, key);
    if (cb != NULL) {
        cb(u, MDRV_EVENT_COMPLETE, MDRV_OK, c);
    }
}

static inline void tx_dma_cb(mdrv_dma_t *d, mdrv_xfer_event_t ev, mdrv_status_t st, void *ctx) {
    mdrv_uart_t *u = (mdrv_uart_t *)ctx;
    (void)d;
    if (ev == MDRV_EVENT_COMPLETE) {
        tx_dma_complete(u);
        return;
    }
    uart_state_t s;
    mdrv_crit_key_t key;
    uget(u, &s, &key);
    if (((s.flags & F_TX_ABORTING) != 0U) ||
        ((s.flags & (F_TX_ACTIVE | F_TX_DMA)) != (F_TX_ACTIVE | F_TX_DMA))) {
        mdrv_crit_unlock(key);
        return;
    }
    mdrv_status_t status = (st != MDRV_OK) ? st : MDRV_ERR_DMA;
    mdrv_uart_cb_t cb = tx_take_user(&s, status) ? s.cb : NULL;
    void *c = s.ctx;
    uput(u, &s, key);
    if (cb != NULL) {
        cb(u, MDRV_EVENT_ERROR, status, c);
    }
}
#endif

static inline mdrv_status_t tx_start_dma(mdrv_uart_t *u, const uint8_t *buf, size_t len,
                                         bool async) {
#if MDRV_ENABLE_DMA
    uart_state_t s;
    mdrv_crit_key_t key;
    uget(u, &s, &key);
    mdrv_dma_t *dma = s.txdma;
    s.txbuf = buf;
    s.txlen = len;
    s.txpos = 0U;
    s.txst = MDRV_OK;
    s.flags |= (F_TX_ACTIVE | F_TX_DMA | F_TX_DMA_NOREQ);
    s.flags &= ~(uint32_t)(F_TX_WAITTC | F_TX_ABORTING);
    s.flags = async ? (s.flags | F_TX_USER) : (s.flags & ~(uint32_t)F_TX_USER);
    mdrv_dma_transfer_t tr = {MDRV_DMA_MEM2PERIPH, buf,
                              mdrv_uart_port_dma_addr(&s.ps, MDRV_DIR_TX), len, tx_dma_cb, u};
    uput(u, &s, key);
    mdrv_status_t st = mdrv_dma_start_with_cb(dma, &tr);
    if (st == MDRV_OK) {
        uget(u, &s, &key);
        uint32_t m = F_TX_ACTIVE | F_TX_DMA | F_TX_DMA_NOREQ;
        if ((s.flags & m) == m) {
            s.flags &= ~(uint32_t)F_TX_DMA_NOREQ;
            uart_dma_req_sync(&s);
            uput(u, &s, key);
        } else {
            mdrv_crit_unlock(key);
        }
    } else if (st != MDRV_ERR_TIMEOUT) {
        /* Genuine rollback or unrelated BUSY: the DMA handle did not take
         * ownership, so drop only this direction's attempt (no callback). */
        uget(u, &s, &key);
        (void)tx_take_user(&s, st);
        uput(u, &s, key);
    }
    /* MDRV_ERR_TIMEOUT: EN stuck, DMA handle keeps the buffer; retain the
     * UART direction/claim/context until abort/deinit observes EN=0. */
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

typedef struct {
    bool emit;
    mdrv_xfer_event_t ev;
    mdrv_status_t st;
} rx_evt_t;

static inline void rx_active_byte(uart_state_t *s, uint8_t byte, bool got, mdrv_status_t st,
                                  rx_evt_t *out) {
    if (got && (s->rxpos < s->rxlen)) {
        s->rxbuf[s->rxpos] = byte;
        s->rxpos++;
    }
    if (st != MDRV_OK) {
        out->emit = rx_take_user(s, st);
        return;
    }
    if (s->rxpos >= s->rxlen) {
        out->ev = MDRV_EVENT_COMPLETE;
        out->st = MDRV_OK;
        out->emit = rx_take_user(s, MDRV_OK);
    }
}

static inline void rx_idle_byte(uart_state_t *s, uint8_t byte, bool got, mdrv_status_t st,
                                rx_evt_t *out) {
    bool ring = (s->flags & F_RING_ON) != 0U;
    if (st != MDRV_OK) {
        out->emit = ring;
        return;
    }
    if (!ring || !got) {
        return;
    }
    if (!ring_op(s, &byte, true)) {
        out->st = MDRV_ERR_OVERRUN;
        out->emit = true;
    }
}

static inline void rx_dispatch(uart_state_t *s, uint8_t byte, bool got, mdrv_status_t st,
                               rx_evt_t *out) {
    bool active = ((s->flags & F_RX_ACTIVE) != 0U) && ((s->flags & F_RX_DMA) == 0U);
    if (active) {
        rx_active_byte(s, byte, got, st, out);
    } else {
        rx_idle_byte(s, byte, got, st, out);
    }
}

static inline void rx_isr(mdrv_uart_t *u) {
    for (uint32_t guard = 0U; guard < 16U; guard++) {
        uart_state_t s;
        mdrv_crit_key_t key;
        uget(u, &s, &key);
        if ((s.flags & (F_RX_ABORTING | F_RX_DMA)) != 0U) {
            mdrv_crit_unlock(key);
            return;
        }
        uint8_t byte = 0U;
        bool got = false;
        mdrv_status_t st = rx_take(&s.ps, &byte, &got);
        if (!got && (st == MDRV_OK)) {
            mdrv_crit_unlock(key);
            return;
        }
        rx_evt_t out = {false, MDRV_EVENT_ERROR, st};
        rx_dispatch(&s, byte, got, st, &out);
        mdrv_uart_cb_t cb = out.emit ? s.cb : NULL;
        void *ctx = s.ctx;
        uput(u, &s, key);
        if (cb != NULL) {
            cb(u, out.ev, out.st, ctx);
        }
        if (st != MDRV_OK) {
            return; /* one error event per ISR entry; remaining bytes stay queued */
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
    s.flags &= ~(uint32_t)(F_RX_DMA | F_RX_ABORTING);
    if (pos >= len) {
        s.flags &= ~(uint32_t)(F_RX_ACTIVE | F_RX_USER);
        s.rxbuf = NULL;
        s.rxlen = 0U;
        s.rxpos = 0U;
        uput(u, &s, key);
        return;
    }
    s.flags |= F_RX_ACTIVE;
    s.flags = async ? (s.flags | F_RX_USER) : (s.flags & ~(uint32_t)F_RX_USER);
    mdrv_uart_port_irq_enable(&s.ps, true);
    mdrv_uart_port_rx_irq_set(&s.ps, true, true);
    uart_dma_req_sync(&s);
    uput(u, &s, key);
}

#if MDRV_ENABLE_DMA
static inline void rx_dma_cb(mdrv_dma_t *d, mdrv_xfer_event_t ev, mdrv_status_t st, void *ctx) {
    mdrv_uart_t *u = (mdrv_uart_t *)ctx;
    (void)d;
    uart_state_t s;
    mdrv_crit_key_t key;
    uget(u, &s, &key);
    if (((s.flags & F_RX_ABORTING) != 0U) ||
        ((s.flags & (F_RX_ACTIVE | F_RX_DMA)) != (F_RX_ACTIVE | F_RX_DMA))) {
        mdrv_crit_unlock(key);
        return;
    }
    bool ok = (ev == MDRV_EVENT_COMPLETE);
    mdrv_status_t status = uart_dma_status(ok, st);
    mdrv_uart_cb_t cb = rx_take_user(&s, status) ? s.cb : NULL;
    void *c = s.ctx;
    uput(u, &s, key);
    if (cb != NULL) {
        cb(u, ok ? MDRV_EVENT_COMPLETE : MDRV_EVENT_ERROR, status, c);
    }
}
#endif

static inline mdrv_status_t rx_start_dma(mdrv_uart_t *u, uint8_t *buf, size_t len, bool async) {
#if MDRV_ENABLE_DMA
    uart_state_t s;
    mdrv_crit_key_t key;
    uget(u, &s, &key);
    mdrv_dma_t *dma = s.rxdma;
    s.rxbuf = buf;
    s.rxlen = len;
    s.rxpos = 0U;
    s.rxst = MDRV_OK;
    s.flags |= (F_RX_ACTIVE | F_RX_DMA | F_RX_DMA_NOREQ);
    s.flags &= ~(uint32_t)F_RX_ABORTING;
    s.flags = async ? (s.flags | F_RX_USER) : (s.flags & ~(uint32_t)F_RX_USER);
    mdrv_dma_transfer_t tr = {MDRV_DMA_PERIPH2MEM, buf,
                              mdrv_uart_port_dma_addr(&s.ps, MDRV_DIR_RX), len, rx_dma_cb, u};
    uput(u, &s, key);
    mdrv_status_t st = mdrv_dma_start_with_cb(dma, &tr);
    if (st == MDRV_OK) {
        uget(u, &s, &key);
        uint32_t m = F_RX_ACTIVE | F_RX_DMA | F_RX_DMA_NOREQ;
        if ((s.flags & m) == m) {
            s.flags &= ~(uint32_t)F_RX_DMA_NOREQ;
            uart_dma_req_sync(&s);
            uput(u, &s, key);
        } else {
            mdrv_crit_unlock(key);
        }
    } else if (st != MDRV_ERR_TIMEOUT) {
        /* Genuine rollback or unrelated BUSY: the DMA handle did not take
         * ownership, so drop only this direction's attempt (no callback). */
        uget(u, &s, &key);
        (void)rx_take_user(&s, st);
        uput(u, &s, key);
    }
    /* MDRV_ERR_TIMEOUT: EN stuck, DMA handle keeps the buffer; retain the
     * UART direction/claim/context until abort/deinit observes EN=0. */
    return st;
#else
    (void)u;
    (void)buf;
    (void)len;
    (void)async;
    return MDRV_ERR_UNSUPPORTED;
#endif
}

/* ---------------------------------------------------- Stop / abort / wait */
static inline void uart_restore_rx_irq(uart_state_t *s) {
    if (((s->flags & F_RING_ON) != 0U) || (s->rxmode == (uint32_t)MDRV_XFER_IRQ)) {
        mdrv_uart_port_irq_enable(&s->ps, true);
        mdrv_uart_port_rx_irq_set(&s->ps, true, true);
    }
}

static inline mdrv_status_t uart_stop_dma(bool inflight, mdrv_dma_t *dma) {
#if MDRV_ENABLE_DMA
    if (inflight && (dma != NULL)) {
        return mdrv_dma_abort(dma);
    }
#else
    (void)inflight;
    (void)dma;
#endif
    return MDRV_OK;
}

/* Finish a successful direction stop: clear state and emit ABORTED once for
 * an accepted active async transfer (outside the critical section). */
static inline void uart_abort_finish(mdrv_uart_t *u, bool tx) {
    uart_state_t s;
    mdrv_crit_key_t key;
    uget(u, &s, &key);
    bool emit = false;
    if (tx) {
        emit = tx_take_user(&s, MDRV_ERR_ABORTED);
        mdrv_uart_port_clear_flags(&s.ps, MDRV_UART_PSTAT_TC);
    } else {
        emit = rx_take_user(&s, MDRV_ERR_ABORTED);
        mdrv_uart_port_clear_flags(&s.ps, ERR_MASK);
        uart_restore_rx_irq(&s);
    }
    mdrv_uart_cb_t cb = emit ? s.cb : NULL;
    void *ctx = s.ctx;
    uput(u, &s, key);
    if (cb != NULL) {
        cb(u, MDRV_EVENT_ABORTED, MDRV_ERR_ABORTED, ctx);
    }
}

/* Abort one direction. Returns MDRV_OK on success or the hardware stop status
 * (MDRV_ERR_TIMEOUT when EN did not clear); a failed stop leaves the direction
 * active/busy, emits nothing, and can be retried later. */
static inline mdrv_status_t uart_abort_dir(mdrv_uart_t *u, bool tx) {
    uart_state_t s;
    mdrv_crit_key_t key;
    uget(u, &s, &key);
    if ((s.flags & (tx ? F_TX_ACTIVE : F_RX_ACTIVE)) == 0U) {
        mdrv_crit_unlock(key);
        return MDRV_OK;
    }
    bool dma_inflight = (s.flags & (tx ? F_TX_DMA : F_RX_DMA)) != 0U;
    mdrv_dma_t *dma = tx ? s.txdma : s.rxdma;
    s.flags |= tx ? F_TX_ABORTING : F_RX_ABORTING;
    if (tx) {
        mdrv_uart_port_tx_irq_set(&s.ps, false, false);
    } else {
        mdrv_uart_port_rx_irq_set(&s.ps, false, false);
    }
    uput(u, &s, key);
    mdrv_status_t stop = uart_stop_dma(dma_inflight, dma);
    if (stop != MDRV_OK) {
        uget(u, &s, &key);
        s.flags &= ~(uint32_t)(tx ? F_TX_ABORTING : F_RX_ABORTING);
        uput(u, &s, key);
        return stop;
    }
    uart_abort_finish(u, tx);
    return MDRV_OK;
}

/* Blocking-call stop: stops one direction without ever emitting a callback.
 * On a stuck DMA stop the direction stays active/stuck and TIMEOUT is returned. */
static inline mdrv_status_t uart_force_stop(mdrv_uart_t *u, bool tx) {
    uart_state_t s;
    mdrv_crit_key_t key;
    uget(u, &s, &key);
    if ((s.flags & (tx ? F_TX_ACTIVE : F_RX_ACTIVE)) == 0U) {
        mdrv_crit_unlock(key);
        return MDRV_OK;
    }
    bool dma_inflight = (s.flags & (tx ? F_TX_DMA : F_RX_DMA)) != 0U;
    mdrv_dma_t *dma = tx ? s.txdma : s.rxdma;
    s.flags |= tx ? F_TX_ABORTING : F_RX_ABORTING;
    if (tx) {
        mdrv_uart_port_tx_irq_set(&s.ps, false, false);
    } else {
        mdrv_uart_port_rx_irq_set(&s.ps, false, false);
    }
    uput(u, &s, key);
    mdrv_status_t stop = uart_stop_dma(dma_inflight, dma);
    uget(u, &s, &key);
    if (stop != MDRV_OK) {
        s.flags &= ~(uint32_t)(tx ? F_TX_ABORTING : F_RX_ABORTING);
        uput(u, &s, key);
        return stop;
    }
    if (tx) {
        (void)tx_take_user(&s, MDRV_ERR_TIMEOUT);
        mdrv_uart_port_clear_flags(&s.ps, MDRV_UART_PSTAT_TC);
    } else {
        (void)rx_take_user(&s, MDRV_ERR_TIMEOUT);
        mdrv_uart_port_clear_flags(&s.ps, ERR_MASK);
        uart_restore_rx_irq(&s);
    }
    uput(u, &s, key);
    return MDRV_OK;
}

static inline bool dir_active(const mdrv_uart_t *u, bool tx) {
    uart_state_t s;
    mdrv_crit_key_t key;
    uget(u, &s, &key);
    bool active = (s.flags & (tx ? F_TX_ACTIVE : F_RX_ACTIVE)) != 0U;
    mdrv_crit_unlock(key);
    return active;
}

static inline mdrv_status_t dir_wait(mdrv_uart_t *u, bool tx, uint32_t timeout_ms) {
    mdrv_timeout_t deadline = mdrv_timeout_start(mdrv_tick_now_ms(), timeout_ms);
    for (;;) {
        uart_state_t s;
        mdrv_crit_key_t key;
        uget(u, &s, &key);
        bool active = (s.flags & (tx ? F_TX_ACTIVE : F_RX_ACTIVE)) != 0U;
        mdrv_status_t st = tx ? s.txst : s.rxst;
        mdrv_uart_port_state_t ps = s.ps;
        mdrv_crit_unlock(key);
        if (!active) {
            return st;
        }
        if ((timeout_ms == 0U) || deadline_passed(deadline, timeout_ms)) {
            return MDRV_ERR_TIMEOUT;
        }
        mdrv_uart_port_wait_poll(&ps);
    }
}

/* ---------------------------------------------------------- Blocking poll */
static inline mdrv_status_t tx_poll(mdrv_uart_t *u, const uint8_t *buf, size_t len,
                                    uint32_t timeout_ms) {
    mdrv_uart_port_state_t ps;
    mdrv_crit_key_t key = mdrv_crit_lock();
    uart_ps_load(u, &ps);
    mdrv_crit_unlock(key);
    mdrv_timeout_t deadline = mdrv_timeout_start(mdrv_tick_now_ms(), timeout_ms);
    size_t i = 0U;
    while (i < len) {
        if ((mdrv_uart_port_status(&ps) & MDRV_UART_PSTAT_TXE) != 0U) {
            mdrv_uart_port_tx_put(&ps, (uint32_t)buf[i]);
            i++;
        } else if ((timeout_ms == 0U) || deadline_passed(deadline, timeout_ms)) {
            return MDRV_ERR_TIMEOUT;
        }
    }
    while ((mdrv_uart_port_status(&ps) & MDRV_UART_PSTAT_TC) == 0U) {
        if ((timeout_ms == 0U) || deadline_passed(deadline, timeout_ms)) {
            return MDRV_ERR_TIMEOUT;
        }
    }
    return MDRV_OK;
}

static inline mdrv_status_t rx_poll(mdrv_uart_t *u, uint8_t *buf, size_t len,
                                    uint32_t timeout_ms) {
    mdrv_uart_port_state_t ps;
    mdrv_crit_key_t key = mdrv_crit_lock();
    uart_ps_load(u, &ps);
    mdrv_crit_unlock(key);
    mdrv_timeout_t deadline = mdrv_timeout_start(mdrv_tick_now_ms(), timeout_ms);
    size_t got = 0U;
    while (got < len) {
        uint8_t byte = 0U;
        bool have = false;
        mdrv_status_t st = rx_take(&ps, &byte, &have);
        if (have) {
            buf[got] = byte;
            got++;
            if (st != MDRV_OK) {
                return st;
            }
        } else if (st != MDRV_OK) {
            return st;
        } else if ((timeout_ms == 0U) || deadline_passed(deadline, timeout_ms)) {
            return MDRV_ERR_TIMEOUT;
        }
    }
    return MDRV_OK;
}

static inline mdrv_status_t uart_dir_check(mdrv_uart_t *u, bool tx, uint32_t *mode,
                                           bool *ring_on) {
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

#endif /* MDRV_UART_ENGINE_H */
