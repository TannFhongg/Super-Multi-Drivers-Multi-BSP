#include "mdrv_uart_model.h"

#include <string.h>

static const uint16_t k_h7_presc_div[12] = {1U, 2U, 4U, 6U, 8U, 10U, 12U, 16U, 32U, 64U, 128U, 256U};

static void emit_event(mdrv_uart_model_t *m, mdrv_model_event_t evt, uint8_t err_flags) {
    m->last_event = evt;
    m->last_err_flags = err_flags;
    if (evt == MDRV_MODEL_EVT_COMPLETE) {
        m->complete_count++;
    } else if (evt == MDRV_MODEL_EVT_ERROR) {
        m->error_count++;
    } else if (evt == MDRV_MODEL_EVT_ABORTED) {
        m->aborted_count++;
    }
    if (m->cb != NULL) {
        m->cb(evt, err_flags, m->cb_ctx);
    }
}

static bool solve_presc(mdrv_model_family_t family, uint32_t f_ck_hz, uint32_t baud, bool over8,
                        uint8_t presc_code, uint16_t presc_div, mdrv_uart_baud_result_t *out) {
    if ((f_ck_hz == 0U) || (baud == 0U) || ((family == MDRV_MODEL_FAM_F1) && over8)) {
        return false;
    }
    uint64_t f_ck = (uint64_t)f_ck_hz;
    uint64_t b = (uint64_t)baud;
    uint64_t p = (uint64_t)presc_div;
    if (b > (UINT64_MAX / p)) {
        return false;
    }
    uint64_t denom_unit = b * p;
    uint64_t d = (f_ck + (denom_unit / 2U)) / denom_unit;
    uint32_t brr = 0U;

    if (over8) {
        if ((d < 8U) || (d > 0x7FFFU)) {
            return false;
        }
        brr = (uint32_t)(((d >> 3U) << 4U) | (d & 0x7U));
    } else {
        if ((d < 16U) || (d > 0xFFFFU)) {
            return false;
        }
        brr = (uint32_t)d;
    }
    if ((brr < 0x10U) || (brr > 0xFFFFU)) {
        return false;
    }

    uint64_t den = denom_unit * d;
    uint64_t num = (f_ck >= den) ? (f_ck - den) : (den - f_ck);
    out->presc_code = presc_code;
    out->presc_div = presc_div;
    out->divisor_d = (uint32_t)d;
    out->brr = (uint16_t)brr;
    out->actual_baud_floor = (uint32_t)(f_ck / (p * d));
    out->err_permille_floor = (uint32_t)((num * 1000U) / den);
    /* Exact 2.000% check via cross-multiplication (no floor truncation). */
    if ((num * 50U) > den) {
        return false;
    }
    out->valid = true;
    return true;
}

bool mdrv_uart_model_compute_brr(mdrv_model_family_t family, uint32_t f_ck_hz, uint32_t baud,
                                 bool over8, mdrv_uart_baud_result_t *out) {
    if (out == NULL) {
        return false;
    }
    (void)memset(out, 0, sizeof(*out));
    if (family != MDRV_MODEL_FAM_H7) {
        return solve_presc(family, f_ck_hz, baud, over8, 0U, 1U, out);
    }
    for (uint8_t code = 0U; code < 12U; code++) {
        mdrv_uart_baud_result_t cand;
        (void)memset(&cand, 0, sizeof(cand));
        if (solve_presc(family, f_ck_hz, baud, over8, code, k_h7_presc_div[code], &cand)) {
            *out = cand;
            return true;
        }
    }
    return false;
}

bool mdrv_dma_model_conflicts(mdrv_model_family_t family, uint8_t ctrl_a, uint8_t stream_or_ch_a,
                              uint8_t ctrl_b, uint8_t stream_or_ch_b) {
    (void)family;
    /* F1: fixed channels on DMA1 conflict when same (ctrl, channel).
     * F4/H7: streams conflict when same (ctrl, stream) regardless of CHSEL/DMAREQ_ID. */
    return (ctrl_a == ctrl_b) && (stream_or_ch_a == stream_or_ch_b);
}

bool mdrv_uart_model_init(mdrv_uart_model_t *m, uint8_t *rx_buf, uint8_t *rx_err, size_t rx_cap,
                          bool ovrdis) {
    if ((m == NULL) || ((rx_cap > 0U) && ((rx_buf == NULL) || (rx_err == NULL)))) {
        return false;
    }
    (void)memset(m, 0, sizeof(*m));
    m->rx_buf = rx_buf;
    m->rx_err = rx_err;
    m->rx_cap = rx_cap;
    m->ovrdis = ovrdis;
    return true;
}

void mdrv_uart_model_set_callback(mdrv_uart_model_t *m, mdrv_uart_model_cb_t cb, void *ctx) {
    if (m != NULL) {
        m->cb = cb;
        m->cb_ctx = ctx;
    }
}

void mdrv_uart_model_set_loopback(mdrv_uart_model_t *m, bool enable) {
    if (m != NULL) {
        m->loopback = enable;
    }
}

void mdrv_uart_model_connect_peer(mdrv_uart_model_t *m, mdrv_uart_model_t *peer) {
    if (m != NULL) {
        m->peer = peer;
    }
}

bool mdrv_uart_model_rx_inject(mdrv_uart_model_t *m, uint8_t byte, uint8_t err_flags) {
    if ((m == NULL) || (m->rx_cap == 0U)) {
        return false;
    }
    if (m->rx_count >= m->rx_cap) {
        if (!m->ovrdis) {
            m->ore_pending = true;
            emit_event(m, MDRV_MODEL_EVT_ERROR, MDRV_MODEL_UART_ERR_ORE);
        }
        return false;
    }
    m->rx_buf[m->rx_head] = byte;
    m->rx_err[m->rx_head] = err_flags;
    m->rx_head = (m->rx_head + 1U) % m->rx_cap;
    m->rx_count++;
    if (err_flags != MDRV_MODEL_UART_ERR_NONE) {
        emit_event(m, MDRV_MODEL_EVT_ERROR, err_flags);
    }
    return true;
}

bool mdrv_uart_model_rx_pop(mdrv_uart_model_t *m, uint8_t *out_byte, uint8_t *out_err) {
    if ((m == NULL) || (m->rx_count == 0U)) {
        return false;
    }
    uint8_t byte = m->rx_buf[m->rx_tail];
    uint8_t err = m->rx_err[m->rx_tail];
    m->rx_tail = (m->rx_tail + 1U) % m->rx_cap;
    m->rx_count--;
    if (out_byte != NULL) {
        *out_byte = byte;
    }
    if (out_err != NULL) {
        *out_err = err;
    }
    return true;
}

void mdrv_uart_model_inject_idle(mdrv_uart_model_t *m) {
    if (m != NULL) {
        m->idle_pending = true;
    }
}

bool mdrv_uart_model_take_idle(mdrv_uart_model_t *m) {
    if ((m == NULL) || !m->idle_pending) {
        return false;
    }
    m->idle_pending = false;
    return true;
}

bool mdrv_uart_model_take_ore(mdrv_uart_model_t *m) {
    if ((m == NULL) || !m->ore_pending) {
        return false;
    }
    m->ore_pending = false;
    return true;
}

bool mdrv_uart_model_tx_start(mdrv_uart_model_t *m, const uint8_t *data, size_t len) {
    if ((m == NULL) || m->tx_active || ((len > 0U) && (data == NULL))) {
        return false;
    }
    if (len == 0U) {
        return true; /* Zero-length transfer: no callback emitted (ADR-0003). */
    }
    m->tx_src = data;
    m->tx_len = len;
    m->tx_pos = 0U;
    m->tx_active = true;
    return true;
}

size_t mdrv_uart_model_tx_step(mdrv_uart_model_t *m, size_t max_bytes, uint8_t inject_err) {
    if ((m == NULL) || !m->tx_active || (max_bytes == 0U)) {
        return 0U;
    }
    if (inject_err != MDRV_MODEL_UART_ERR_NONE) {
        m->tx_active = false;
        m->tx_src = NULL;
        emit_event(m, MDRV_MODEL_EVT_ERROR, inject_err);
        return 0U;
    }
    size_t sent = 0U;
    while ((sent < max_bytes) && (m->tx_pos < m->tx_len)) {
        uint8_t byte = m->tx_src[m->tx_pos++];
        if (m->loopback) {
            (void)mdrv_uart_model_rx_inject(m, byte, MDRV_MODEL_UART_ERR_NONE);
        }
        if (m->peer != NULL) {
            (void)mdrv_uart_model_rx_inject(m->peer, byte, MDRV_MODEL_UART_ERR_NONE);
        }
        sent++;
    }
    if (m->tx_pos == m->tx_len) {
        m->tx_active = false;
        m->tx_src = NULL;
        emit_event(m, MDRV_MODEL_EVT_COMPLETE, MDRV_MODEL_UART_ERR_NONE);
    }
    return sent;
}

bool mdrv_uart_model_tx_abort(mdrv_uart_model_t *m) {
    if ((m == NULL) || !m->tx_active) {
        return false;
    }
    m->tx_active = false;
    m->tx_src = NULL;
    emit_event(m, MDRV_MODEL_EVT_ABORTED, MDRV_MODEL_UART_ERR_NONE);
    return true;
}
