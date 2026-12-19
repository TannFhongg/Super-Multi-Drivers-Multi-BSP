#ifndef MDRV_SHADOW_COMMON_H
#define MDRV_SHADOW_COMMON_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MDRV_SHADOW_RX_CAP 64U
#define MDRV_SHADOW_TX_CAP 128U

/* Per-byte receive error flags aligned with STM32 USART SR/ISR low bits. */
#define MDRV_SHADOW_ERR_NONE 0x00U
#define MDRV_SHADOW_ERR_PE   0x01U
#define MDRV_SHADOW_ERR_FE   0x02U
#define MDRV_SHADOW_ERR_NE   0x04U
#define MDRV_SHADOW_ERR_ORE  0x08U

typedef struct {
    uint8_t data;
    uint8_t err_flags;
} mdrv_shadow_rx_item_t;

typedef struct {
    mdrv_shadow_rx_item_t rx_q[MDRV_SHADOW_RX_CAP];
    size_t rx_head;
    size_t rx_tail;
    size_t rx_count;
    bool rx_overflow;

    uint8_t tx_buf[MDRV_SHADOW_TX_CAP];
    size_t tx_count;
    bool tx_overflow;

    bool loopback;
    bool sr_read_armed;
    bool tc_cleared;
    uint32_t tx_stall_polls;
    uint32_t tx_polls_left;
    uint32_t ack_delay_polls;
    uint32_t teack_polls_left;
    uint32_t reack_polls_left;

    uint32_t unclocked_access_count;
    uint32_t brr_write_while_enabled_count;
    uint32_t presc_write_while_enabled_count;
} mdrv_shadow_uart_ctl_t;

typedef struct {
    uint32_t en_clear_delay_polls;
    uint32_t en_clear_polls_left;
    bool en_clear_pending;
    uint32_t unclocked_access_count;
    uint32_t mem2mem_invalid_ctrl_count;
} mdrv_shadow_dma_ctl_t;

void mdrv_shadow_uart_ctl_reset(mdrv_shadow_uart_ctl_t *ctl);
bool mdrv_shadow_uart_rx_push(mdrv_shadow_uart_ctl_t *ctl, uint8_t byte, uint8_t err_flags);
bool mdrv_shadow_uart_rx_peek(const mdrv_shadow_uart_ctl_t *ctl, mdrv_shadow_rx_item_t *out);
bool mdrv_shadow_uart_rx_pop(mdrv_shadow_uart_ctl_t *ctl, mdrv_shadow_rx_item_t *out);
void mdrv_shadow_uart_rx_flush(mdrv_shadow_uart_ctl_t *ctl);

bool mdrv_shadow_uart_tx_push(mdrv_shadow_uart_ctl_t *ctl, uint8_t byte);
size_t mdrv_shadow_uart_tx_count(const mdrv_shadow_uart_ctl_t *ctl);
size_t mdrv_shadow_uart_tx_copy(const mdrv_shadow_uart_ctl_t *ctl, uint8_t *out, size_t max_len);
void mdrv_shadow_uart_tx_clear(mdrv_shadow_uart_ctl_t *ctl);

void mdrv_shadow_dma_ctl_reset(mdrv_shadow_dma_ctl_t *ctl);

#ifdef __cplusplus
}
#endif

#endif /* MDRV_SHADOW_COMMON_H */
