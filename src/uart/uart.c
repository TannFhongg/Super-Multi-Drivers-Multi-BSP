/* uart.c — portable USART/UART driver (poll, IRQ and DMA engines).
 * Register access lives in src/port/<family>/uart_v1.c (F1/F4) and uart_v2.c
 * (H7) behind uart_port.h. All transfer state lives in the caller-owned
 * mdrv_uart_t handle; the only shared mutable state is the BSP-owned owner
 * table in core/irq_bindings.h (boards/common/irq_bindings.c), updated under a
 * short mdrv_crit_lock(). Engine helpers live in uart_internal.h and
 * uart_engine.h (included here only) to keep each file within the 600-line
 * limit. */
#include "uart/uart_internal.h"
#include "uart/uart_engine.h"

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
    if (idx >= UART_OWNER_SLOTS) {
        return false;
    }
    *slot = idx;
    return true;
}

static bool uart_cfg_modes_ok(const mdrv_uart_config_t *cfg) {
    bool ring_pair = (cfg->rx_ring == NULL) == (cfg->rx_ring_len == 0U);
    if ((uint32_t)cfg->format > (uint32_t)MDRV_UART_FMT_9O1) {
        return false;
    }
    if ((uint32_t)cfg->tx_mode > (uint32_t)MDRV_XFER_DMA) {
        return false;
    }
    if ((uint32_t)cfg->rx_mode > (uint32_t)MDRV_XFER_DMA) {
        return false;
    }
    return (cfg->baud != 0U) && ring_pair;
}

static bool uart_cfg_dma_ok(const mdrv_uart_config_t *cfg) {
    bool tx_dma = (cfg->tx_mode == MDRV_XFER_DMA);
    bool rx_dma = (cfg->rx_mode == MDRV_XFER_DMA);
    if (tx_dma && (cfg->tx_dma == NULL)) {
        return false;
    }
    if (rx_dma && (cfg->rx_dma == NULL)) {
        return false;
    }
    if (tx_dma && rx_dma && (cfg->tx_dma == cfg->rx_dma)) {
        return false;
    }
    return true;
}

static bool uart_cfg_valid(const mdrv_uart_config_t *cfg) {
    return uart_cfg_modes_ok(cfg) && uart_cfg_dma_ok(cfg);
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
#if !MDRV_ENABLE_DMA
    if ((cfg->tx_mode == MDRV_XFER_DMA) || (cfg->rx_mode == MDRV_XFER_DMA)) {
        return MDRV_ERR_UNSUPPORTED;
    }
#endif
    if (!mdrv_uart_port_format_supported(cfg->format)) {
        return MDRV_ERR_UNSUPPORTED;
    }
    uint32_t fck = mdrv_uart_port_clock_hz(id);
    return mdrv_uart_baud_calc(fck, cfg->baud, uart_h7_presc(), baud);
}

static mdrv_status_t uart_check_dma_route(const mdrv_uart_config_t *cfg, mdrv_uart_id_t id) {
#if MDRV_ENABLE_DMA
    if (cfg->tx_mode == MDRV_XFER_DMA) {
        mdrv_status_t st = mdrv_dma_check_uart_route(cfg->tx_dma, id, MDRV_DIR_TX);
        if (st != MDRV_OK) {
            return st;
        }
    }
    if (cfg->rx_mode == MDRV_XFER_DMA) {
        mdrv_status_t st = mdrv_dma_check_uart_route(cfg->rx_dma, id, MDRV_DIR_RX);
        if (st != MDRV_OK) {
            return st;
        }
    }
#else
    (void)cfg;
    (void)id;
#endif
    return MDRV_OK;
}

static mdrv_status_t uart_init_claim(mdrv_uart_t *u, mdrv_uart_id_t id,
                                     const mdrv_uart_config_t *cfg, mdrv_uart_baud_t *baud,
                                     uint32_t *slot) {
    if ((cfg == NULL) || !uart_cfg_valid(cfg) || !uart_id_slot(id, slot)) {
        return MDRV_ERR_ARG;
    }
    mdrv_status_t st = uart_check_dma_route(cfg, id);
    if (st != MDRV_OK) {
        return st;
    }
    /* ADR-0003 precedence: ARG -> STATE -> BUSY -> UNSUPPORTED -> clock ARG. */
    uart_state_t s;
    mdrv_crit_key_t key;
    uget(u, &s, &key);
    if (s.magic == U_MAGIC) {
        mdrv_crit_unlock(key);
        return MDRV_ERR_STATE;
    }
    if (mdrv_uart_owners[*slot] != NULL) {
        mdrv_crit_unlock(key);
        return MDRV_ERR_BUSY;
    }
    (void)memset(u->priv, 0, sizeof(u->priv));
    mdrv_uart_owners[*slot] = u;
    mdrv_crit_unlock(key);
    st = uart_init_validate(id, cfg, baud);
    if (st != MDRV_OK) {
        key = mdrv_crit_lock();
        if (mdrv_uart_owners[*slot] == u) {
            mdrv_uart_owners[*slot] = NULL;
        }
        mdrv_crit_unlock(key);
    }
    return st;
}

mdrv_status_t mdrv_uart_init(mdrv_uart_t *u, mdrv_uart_id_t id, const mdrv_uart_config_t *cfg) {
    mdrv_uart_baud_t baud;
    uint32_t slot = 0U;
    if ((u == NULL) || (cfg == NULL)) {
        return MDRV_ERR_ARG;
    }
    mdrv_status_t st = uart_init_claim(u, id, cfg, &baud, &slot);
    if (st != MDRV_OK) {
        return st;
    }
    uart_state_t s;
    (void)memset(&s, 0, sizeof(s));
    st = mdrv_uart_port_init(&s.ps, id, cfg, &baud);
    if (st != MDRV_OK) {
        mdrv_uart_port_deinit(&s.ps);
        mdrv_crit_key_t key = mdrv_crit_lock();
        if (mdrv_uart_owners[slot] == u) {
            mdrv_uart_owners[slot] = NULL;
        }
        mdrv_crit_unlock(key);
        return st;
    }
    uart_fill_state(&s, id, cfg);
    mdrv_crit_key_t key = mdrv_crit_lock();
    (void)memcpy(u->priv, &s, sizeof(s));
    mdrv_crit_unlock(key);
    /* Publish the handle state before enabling RX interrupt sources so an
     * incoming IRQ always observes a valid owner-bound handle. */
    if ((cfg->rx_mode == MDRV_XFER_IRQ) || (cfg->rx_ring != NULL)) {
        mdrv_uart_port_irq_enable(&s.ps, true);
        mdrv_uart_port_rx_irq_set(&s.ps, true, true);
    }
    return MDRV_OK;
}

mdrv_status_t mdrv_uart_deinit(mdrv_uart_t *u) {
    if (u == NULL) {
        return MDRV_ERR_ARG;
    }
    uart_state_t s;
    mdrv_crit_key_t key;
    uget(u, &s, &key);
    bool valid = (s.magic == U_MAGIC);
    uint32_t id = s.id;
    mdrv_crit_unlock(key);
    if (!valid) {
        return MDRV_OK; /* idempotent */
    }
    mdrv_status_t st_tx = uart_abort_dir(u, true);
    mdrv_status_t st_rx = uart_abort_dir(u, false);
    if ((st_tx != MDRV_OK) || (st_rx != MDRV_OK)) {
        return MDRV_ERR_TIMEOUT; /* hardware still active: slot/handle retained */
    }
    uget(u, &s, &key);
    mdrv_uart_port_tx_irq_set(&s.ps, false, false);
    mdrv_uart_port_rx_irq_set(&s.ps, false, false);
    mdrv_uart_port_dma_set(&s.ps, false, false);
    mdrv_uart_port_irq_enable(&s.ps, false);
    mdrv_uart_port_clear_flags(&s.ps, ERR_MASK | MDRV_UART_PSTAT_TC);
    mdrv_uart_port_state_t ps = s.ps;
    uput(u, &s, key);
    mdrv_uart_port_deinit(&ps);
    uint32_t slot = 0U;
    if (uart_id_slot((mdrv_uart_id_t)id, &slot)) {
        key = mdrv_crit_lock();
        if (mdrv_uart_owners[slot] == u) {
            mdrv_uart_owners[slot] = NULL;
        }
        mdrv_crit_unlock(key);
    }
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
        (void)uart_force_stop(u, x->tx);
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
    mdrv_status_t res = MDRV_OK;
    if (dir != MDRV_DIR_RX) {
        mdrv_status_t st = uart_abort_dir(u, true);
        if (st != MDRV_OK) {
            res = st;
        }
    }
    if (dir != MDRV_DIR_TX) {
        mdrv_status_t st = uart_abort_dir(u, false);
        if ((st != MDRV_OK) && (res == MDRV_OK)) {
            res = st;
        }
    }
    return res;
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

static bool uart_rx_irq_owned(uint32_t fl, uint32_t rxmode) {
    if ((fl & F_RX_DMA) != 0U) {
        return false;
    }
    return ((fl & F_RING_ON) != 0U) || (rxmode == (uint32_t)MDRV_XFER_IRQ);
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
    key = mdrv_crit_lock();
    (void)memcpy(&s, u->priv, sizeof(s));
    if (s.magic != U_MAGIC) {
        mdrv_crit_unlock(key);
        return;
    }
    uint32_t fl = s.flags;
    uint32_t p = mdrv_uart_port_status(&s.ps);
    bool rx_owned = uart_rx_irq_owned(fl, s.rxmode);
    mdrv_crit_unlock(key);
    if (rx_owned && ((fl & F_RX_ABORTING) == 0U) &&
        ((p & (MDRV_UART_PSTAT_RXNE | ERR_MASK)) != 0U)) {
        rx_isr(u);
    }
    if (((fl & F_TX_ABORTING) == 0U) && ((fl & F_TX_ACTIVE) != 0U) &&
        ((p & (MDRV_UART_PSTAT_TC | MDRV_UART_PSTAT_TXE)) != 0U)) {
        tx_isr(u);
    }
}
