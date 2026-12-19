#include "mdrv_shadow_common.h"

#include <string.h>

void mdrv_shadow_uart_ctl_reset(mdrv_shadow_uart_ctl_t *ctl) {
    if (ctl == NULL) {
        return;
    }
    (void)memset(ctl, 0, sizeof(*ctl));
}

bool mdrv_shadow_uart_rx_push(mdrv_shadow_uart_ctl_t *ctl, uint8_t byte, uint8_t err_flags) {
    if (ctl == NULL) {
        return false;
    }
    if (ctl->rx_count >= MDRV_SHADOW_RX_CAP) {
        ctl->rx_overflow = true;
        return false;
    }
    ctl->rx_q[ctl->rx_head].data = byte;
    ctl->rx_q[ctl->rx_head].err_flags = err_flags;
    ctl->rx_head = (ctl->rx_head + 1U) % MDRV_SHADOW_RX_CAP;
    ctl->rx_count++;
    return true;
}

bool mdrv_shadow_uart_rx_peek(const mdrv_shadow_uart_ctl_t *ctl, mdrv_shadow_rx_item_t *out) {
    if ((ctl == NULL) || (out == NULL) || (ctl->rx_count == 0U)) {
        return false;
    }
    *out = ctl->rx_q[ctl->rx_tail];
    return true;
}

bool mdrv_shadow_uart_rx_pop(mdrv_shadow_uart_ctl_t *ctl, mdrv_shadow_rx_item_t *out) {
    if ((ctl == NULL) || (ctl->rx_count == 0U)) {
        return false;
    }
    mdrv_shadow_rx_item_t item = ctl->rx_q[ctl->rx_tail];
    ctl->rx_tail = (ctl->rx_tail + 1U) % MDRV_SHADOW_RX_CAP;
    ctl->rx_count--;
    if (out != NULL) {
        *out = item;
    }
    return true;
}

void mdrv_shadow_uart_rx_flush(mdrv_shadow_uart_ctl_t *ctl) {
    if (ctl == NULL) {
        return;
    }
    ctl->rx_head = 0U;
    ctl->rx_tail = 0U;
    ctl->rx_count = 0U;
    ctl->rx_overflow = false;
}

bool mdrv_shadow_uart_tx_push(mdrv_shadow_uart_ctl_t *ctl, uint8_t byte) {
    if (ctl == NULL) {
        return false;
    }
    if (ctl->tx_count >= MDRV_SHADOW_TX_CAP) {
        ctl->tx_overflow = true;
        return false;
    }
    ctl->tx_buf[ctl->tx_count] = byte;
    ctl->tx_count++;
    return true;
}

size_t mdrv_shadow_uart_tx_count(const mdrv_shadow_uart_ctl_t *ctl) {
    if (ctl == NULL) {
        return 0U;
    }
    return ctl->tx_count;
}

size_t mdrv_shadow_uart_tx_copy(const mdrv_shadow_uart_ctl_t *ctl, uint8_t *out, size_t max_len) {
    if ((ctl == NULL) || (out == NULL) || (max_len == 0U)) {
        return 0U;
    }
    size_t n = (ctl->tx_count < max_len) ? ctl->tx_count : max_len;
    (void)memcpy(out, ctl->tx_buf, n);
    return n;
}

void mdrv_shadow_uart_tx_clear(mdrv_shadow_uart_ctl_t *ctl) {
    if (ctl == NULL) {
        return;
    }
    ctl->tx_count = 0U;
    ctl->tx_overflow = false;
}

void mdrv_shadow_dma_ctl_reset(mdrv_shadow_dma_ctl_t *ctl) {
    if (ctl == NULL) {
        return;
    }
    (void)memset(ctl, 0, sizeof(*ctl));
}
