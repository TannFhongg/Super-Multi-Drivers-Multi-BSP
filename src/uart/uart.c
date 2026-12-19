/* uart.c — portable USART/UART driver (poll, IRQ and DMA engines).
 * Register access lives in src/port/<family>/uart_v1.c (F1/F4) and uart_v2.c
 * (H7) behind uart_port.h. All transfer state lives in the caller-owned
 * mdrv_uart_t handle; the only shared mutable state is the BSP-owned owner
 * table in core/irq_bindings.h (boards/common/irq_bindings.c), updated under a
 * short mdrv_crit_lock(). Engine helpers live in uart_internal.h (included
 * here only) to keep each file within the 600-line limit. */
#include "uart/uart_internal.h"

/* Baud computation (ADR-0013): OVER16 only, exact <= 2 % error (see
 * docs/hw/timing-uart.md); H7 tries PRESC codes 0..11 in k_h7_presc order. */
static const uint16_t k_h7_presc[12] = {1U, 2U, 4U, 6U, 8U, 10U, 12U, 16U, 32U, 64U, 128U, 256U};

mdrv_status_t mdrv_uart_baud_calc(uint32_t f_ck_hz, uint32_t baud, bool h7_prescaler,
                                  mdrv_uart_baud_t *out) {
    if ((out == NULL) || (f_ck_hz == 0U) || (baud == 0U)) {
        return MDRV_ERR_ARG;
    }
    uint64_t fck = (uint64_t)f_ck_hz;
    uint64_t b = (uint64_t)baud;
    uint32_t tries = h7_prescaler ? 12U : 1U;
    for (uint32_t code = 0U; code < tries; code++) {
        uint64_t presc = (uint64_t)k_h7_presc[code];
        uint64_t unit = b * presc;
        uint64_t d = (fck + (unit / 2U)) / unit;
        if ((d < 0x10U) || (d > 0xFFFFU)) {
            continue;
        }
        uint64_t den = unit * d;
        uint64_t num = (fck >= den) ? (fck - den) : (den - fck);
        if ((num * 50U) > den) {
            continue;
        }
        out->presc_code = (uint8_t)code;
        out->brr = (uint16_t)d;
        out->actual_baud = (uint32_t)(fck / (presc * d));
        return MDRV_OK;
    }
    return MDRV_ERR_ARG;
}

static bool uart_id_slot(mdrv_uart_id_t id, uint32_t *slot) {
    if (!mdrv_uart_port_id_valid(id)) {
        return false;
    }
    uint32_t idx = (uint32_t)id - 1U;
    if (idx >= MDRV_UART_MAX_INSTANCES) {
        return false;
    }
    *slot = idx;
    return true;
}

static bool uart_cfg_valid(const mdrv_uart_config_t *cfg) {
    if (((cfg->rx_ring == NULL) != (cfg->rx_ring_len == 0U)) || (cfg->baud == 0U) ||
        ((uint32_t)cfg->format > (uint32_t)MDRV_UART_FMT_9O1) ||
        ((uint32_t)cfg->tx_mode > (uint32_t)MDRV_XFER_DMA) ||
        ((uint32_t)cfg->rx_mode > (uint32_t)MDRV_XFER_DMA)) {
        return false;
    }
    if ((cfg->tx_mode == MDRV_XFER_DMA) && (cfg->tx_dma == NULL)) {
        return false;
    }
    return (cfg->rx_mode != MDRV_XFER_DMA) || (cfg->rx_dma != NULL);
}

static void uart_fill_state(uart_state_t *s, mdrv_uart_id_t id, const mdrv_uart_config_t *cfg) {
    s->magic = U_MAGIC;
    s->id = (uint32_t)id;
    s->txmode = (uint32_t)cfg->tx_mode;
    s->rxmode = (uint32_t)cfg->rx_mode;
    s->cb = cfg->cb;
    s->ctx = cfg->cb_ctx;
    s->txdma = cfg->tx_dma;
    s->rxdma = cfg->rx_dma;
    if (cfg->rx_ring != NULL) {
        s->ring = cfg->rx_ring;
        s->ringsz = cfg->rx_ring_len;
        s->flags |= F_RING_ON;
    }
}

static bool uart_h7_presc(void) {
#if defined(MDRV_FAMILY_H7) && MDRV_FAMILY_H7
    return true;
#else
    return false;
#endif
}

static mdrv_status_t uart_init_validate(mdrv_uart_id_t id, const mdrv_uart_config_t *cfg,
                                        mdrv_uart_baud_t *baud) {
    if (!mdrv_uart_port_format_supported(cfg->format)) {
        return MDRV_ERR_UNSUPPORTED;
    }
    uint32_t fck = mdrv_uart_port_clock_hz(id);
    return mdrv_uart_baud_calc(fck, cfg->baud, uart_h7_presc(), baud);
}

static mdrv_status_t uart_init_claim(mdrv_uart_t *u, mdrv_uart_id_t id,
                                     const mdrv_uart_config_t *cfg, mdrv_uart_baud_t *baud) {
    uint32_t slot = 0U;
    if ((cfg == NULL) || !uart_cfg_valid(cfg) || !uart_id_slot(id, &slot)) {
        return MDRV_ERR_ARG;
    }
    /* ADR-0003 precedence: ARG -> STATE -> BUSY -> UNSUPPORTED -> (clock ARG). */
    uart_state_t s;
    mdrv_crit_key_t key;
    uget(u, &s, &key);
    if (s.magic == U_MAGIC) {
        mdrv_crit_unlock(key);
        return MDRV_ERR_STATE;
    }
    if (mdrv_uart_owners[slot] != NULL) {
        mdrv_crit_unlock(key);
        return MDRV_ERR_BUSY;
    }
    mdrv_crit_unlock(key);
    mdrv_status_t st = uart_init_validate(id, cfg, baud);
    if (st != MDRV_OK) {
        return st;
    }
    key = mdrv_crit_lock();
    bool claimed = (mdrv_uart_owners[slot] != NULL);
    if (!claimed) {
        mdrv_uart_owners[slot] = u;
    }
    mdrv_crit_unlock(key);
    return claimed ? MDRV_ERR_BUSY : MDRV_OK;
}

mdrv_status_t mdrv_uart_init(mdrv_uart_t *u, mdrv_uart_id_t id, const mdrv_uart_config_t *cfg) {
    mdrv_uart_baud_t baud;
    if ((u == NULL) || (cfg == NULL)) {
        return MDRV_ERR_ARG;
    }
    mdrv_status_t st = uart_init_claim(u, id, cfg, &baud);
    if (st != MDRV_OK) {
        return st;
    }
    uint32_t slot = 0U;
    (void)uart_id_slot(id, &slot);
    uart_state_t s;
    (void)memset(&s, 0, sizeof(s));
    st = mdrv_uart_port_init(&s.ps, id, cfg, &baud);
    if (st != MDRV_OK) {
        mdrv_crit_key_t key = mdrv_crit_lock();
        if (mdrv_uart_owners[slot] == u) {
            mdrv_uart_owners[slot] = NULL;
        }
        mdrv_crit_unlock(key);
        return st;
    }
    uart_fill_state(&s, id, cfg);
    if ((cfg->rx_mode == MDRV_XFER_IRQ) || (cfg->rx_ring != NULL)) {
        mdrv_uart_port_irq_enable(&s.ps, true);
        mdrv_uart_port_rx_irq_set(&s.ps, true, true);
    }
    mdrv_crit_key_t key = mdrv_crit_lock();
    (void)memcpy(u->priv, &s, sizeof(s));
    mdrv_crit_unlock(key);
    return MDRV_OK;
}

static void uart_abort_dir(mdrv_uart_t *u, bool tx) {
    uart_state_t s;
    mdrv_crit_key_t key;
    uget(u, &s, &key);
    bool active = (s.flags & (tx ? F_TX_ACTIVE : F_RX_ACTIVE)) != 0U;
    bool user = active && ((s.flags & (tx ? F_TX_USER : F_RX_USER)) != 0U);
    mdrv_uart_cb_t cb = s.cb;
    void *ctx = s.ctx;
    mdrv_crit_unlock(key);
    if (!active) {
        return;
    }
    uart_force_stop(u, tx);
    uget(u, &s, &key);
    if (tx) {
        s.txst = MDRV_ERR_ABORTED;
    } else {
        s.rxst = MDRV_ERR_ABORTED;
    }
    uput(u, &s, key);
    if (user && (cb != NULL)) {
        cb(u, MDRV_EVENT_ABORTED, MDRV_ERR_ABORTED, ctx);
    }
}

mdrv_status_t mdrv_uart_deinit(mdrv_uart_t *u) {
    if (u == NULL) {
        return MDRV_ERR_ARG;
    }
    uart_state_t s;
    mdrv_crit_key_t key;
    uget(u, &s, &key);
    bool valid = (s.magic == U_MAGIC);
    mdrv_crit_unlock(key);
    if (!valid) {
        return MDRV_OK; /* idempotent */
    }
    uart_abort_dir(u, true);
    uart_abort_dir(u, false);
    uint32_t slot = 0U;
    if (uart_id_slot((mdrv_uart_id_t)s.id, &slot)) {
        key = mdrv_crit_lock();
        if (mdrv_uart_owners[slot] == u) {
            mdrv_uart_owners[slot] = NULL;
        }
        mdrv_crit_unlock(key);
    }
    mdrv_uart_port_tx_irq_set(&s.ps, false, false);
    mdrv_uart_port_rx_irq_set(&s.ps, false, false);
    mdrv_uart_port_deinit(&s.ps);
    key = mdrv_crit_lock();
    (void)memset(u->priv, 0, sizeof(u->priv));
    mdrv_crit_unlock(key);
    return MDRV_OK;
}

typedef struct {
    bool tx;
    const uint8_t *cbuf;
    uint8_t *rbuf;
    size_t len;
    uint32_t timeout_ms;
} uart_xfer_t;

static mdrv_status_t uart_start_engine(mdrv_uart_t *u, const uart_xfer_t *x, uint32_t mode,
                                       bool async) {
    if (mode == (uint32_t)MDRV_XFER_DMA) {
        return x->tx ? tx_start_dma(u, x->cbuf, x->len, async)
                     : rx_start_dma(u, x->rbuf, x->len, async);
    }
    if (x->tx) {
        tx_start_irq(u, x->cbuf, x->len, async);
    } else {
        rx_start_irq(u, x->rbuf, x->len, async);
    }
    return MDRV_OK;
}

static mdrv_status_t uart_run_wait(mdrv_uart_t *u, const uart_xfer_t *x, uint32_t mode,
                                   bool ring_on) {
    if (!x->tx && (mode == (uint32_t)MDRV_XFER_IRQ) && ring_on && !dir_active(u, false)) {
        return MDRV_OK; /* satisfied from the ring without waiting */
    }
    mdrv_status_t st = dir_wait(u, x->tx, x->timeout_ms);
    if (st != MDRV_OK) {
        uart_force_stop(u, x->tx);
    }
    return st;
}

static mdrv_status_t uart_run_poll(mdrv_uart_t *u, const uart_xfer_t *x, bool async) {
    if (async) {
        return MDRV_ERR_UNSUPPORTED;
    }
    return x->tx ? tx_poll(u, x->cbuf, x->len, x->timeout_ms)
                 : rx_poll(u, x->rbuf, x->len, x->timeout_ms);
}

static mdrv_status_t uart_run(mdrv_uart_t *u, const uart_xfer_t *x, bool async) {
    const void *ptr = x->tx ? (const void *)x->cbuf : (const void *)x->rbuf;
    if ((u == NULL) || ((ptr == NULL) && (x->len > 0U))) {
        return MDRV_ERR_ARG;
    }
    uint32_t mode = 0U;
    bool ring_on = false;
    mdrv_status_t st = uart_dir_check(u, x->tx, &mode, &ring_on);
    if (st != MDRV_OK) {
        return st;
    }
    if (x->len == 0U) {
        return MDRV_OK; /* zero-length: no hardware access, no callback */
    }
    if (mode == (uint32_t)MDRV_XFER_POLL) {
        return uart_run_poll(u, x, async);
    }
    st = uart_start_engine(u, x, mode, async);
    if ((st != MDRV_OK) || async) {
        return st;
    }
    return uart_run_wait(u, x, mode, ring_on);
}

mdrv_status_t mdrv_uart_write(mdrv_uart_t *u, const uint8_t *buf, size_t len,
                              uint32_t timeout_ms) {
    uart_xfer_t x = {true, buf, NULL, len, timeout_ms};
    return uart_run(u, &x, false);
}

mdrv_status_t mdrv_uart_read(mdrv_uart_t *u, uint8_t *buf, size_t len, uint32_t timeout_ms) {
    uart_xfer_t x = {false, NULL, buf, len, timeout_ms};
    return uart_run(u, &x, false);
}

mdrv_status_t mdrv_uart_write_async(mdrv_uart_t *u, const uint8_t *buf, size_t len) {
    uart_xfer_t x = {true, buf, NULL, len, 0U};
    return uart_run(u, &x, true);
}

mdrv_status_t mdrv_uart_read_async(mdrv_uart_t *u, uint8_t *buf, size_t len) {
    uart_xfer_t x = {false, NULL, buf, len, 0U};
    return uart_run(u, &x, true);
}

mdrv_status_t mdrv_uart_abort(mdrv_uart_t *u, mdrv_dir_t dir) {
    if ((u == NULL) || ((uint32_t)dir > (uint32_t)MDRV_DIR_BOTH)) {
        return MDRV_ERR_ARG;
    }
    uart_state_t s;
    mdrv_crit_key_t key;
    uget(u, &s, &key);
    bool valid = (s.magic == U_MAGIC);
    mdrv_crit_unlock(key);
    if (!valid) {
        return MDRV_ERR_STATE;
    }
    if (dir != MDRV_DIR_RX) {
        uart_abort_dir(u, true);
    }
    if (dir != MDRV_DIR_TX) {
        uart_abort_dir(u, false);
    }
    return MDRV_OK;
}

size_t mdrv_uart_rx_ring_count(const mdrv_uart_t *u) {
    if (u == NULL) {
        return 0U;
    }
    uart_state_t s;
    mdrv_crit_key_t key;
    uget(u, &s, &key);
    size_t n = 0U;
    if ((s.magic == U_MAGIC) && ((s.flags & F_RING_ON) != 0U)) {
        n = s.ringcnt;
    }
    mdrv_crit_unlock(key);
    return n;
}

mdrv_status_t mdrv_uart_rx_ring_read(mdrv_uart_t *u, uint8_t *buf, size_t len,
                                     size_t *out_read) {
    if ((u == NULL) || (out_read == NULL) || ((buf == NULL) && (len > 0U))) {
        return MDRV_ERR_ARG;
    }
    uart_state_t s;
    mdrv_crit_key_t key;
    uget(u, &s, &key);
    if (s.magic != U_MAGIC) {
        mdrv_crit_unlock(key);
        return MDRV_ERR_STATE;
    }
    size_t got = 0U;
    while ((got < len) && ((s.flags & F_RING_ON) != 0U) && ring_op(&s, &buf[got], false)) {
        got++;
    }
    uput(u, &s, key);
    *out_read = got;
    return MDRV_OK;
}

bool mdrv_uart_is_busy(const mdrv_uart_t *u, mdrv_dir_t dir) {
    if ((u == NULL) || ((uint32_t)dir > (uint32_t)MDRV_DIR_BOTH)) {
        return false;
    }
    uart_state_t s;
    mdrv_crit_key_t key;
    uget(u, &s, &key);
    bool valid = (s.magic == U_MAGIC);
    uint32_t fl = s.flags;
    mdrv_crit_unlock(key);
    bool tx = valid && ((fl & F_TX_ACTIVE) != 0U);
    bool rx = valid && ((fl & F_RX_ACTIVE) != 0U);
    if (dir == MDRV_DIR_TX) {
        return tx;
    }
    if (dir == MDRV_DIR_RX) {
        return rx;
    }
    return tx || rx;
}

void mdrv_uart_irq_handler(mdrv_uart_id_t id) {
    uint32_t slot = 0U;
    if (!uart_id_slot(id, &slot)) {
        return;
    }
    mdrv_crit_key_t key = mdrv_crit_lock();
    mdrv_uart_t *u = mdrv_uart_owners[slot];
    mdrv_crit_unlock(key);
    if (u == NULL) {
        return;
    }
    uart_state_t s;
    mdrv_crit_key_t key2;
    uget(u, &s, &key2);
    uint32_t p = mdrv_uart_port_status(&s.ps);
    uint32_t fl = s.flags;
    mdrv_crit_unlock(key2);
    if ((p & (MDRV_UART_PSTAT_RXNE | ERR_MASK)) != 0U) {
        rx_isr(u);
    }
    if (((p & (MDRV_UART_PSTAT_TC | MDRV_UART_PSTAT_TXE)) != 0U) &&
        ((fl & (F_TX_ACTIVE | F_TX_WAITTC)) != 0U)) {
        tx_isr(u);
    }
}
