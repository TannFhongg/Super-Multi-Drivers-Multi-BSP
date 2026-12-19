#ifndef MDRV_FAKE_UART_PORT_H
#define MDRV_FAKE_UART_PORT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "fake_port_common.h"
#include "uart_port.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MDRV_FAKE_UART_SLOTS  8U
#define MDRV_FAKE_UART_RX_CAP 64U
#define MDRV_FAKE_UART_TX_CAP 128U

typedef struct {
    uint32_t init_calls;
    uint32_t deinit_calls;
    uint32_t irq_enable_calls;
    uint32_t tx_irq_set_calls;
    uint32_t rx_irq_set_calls;
    uint32_t dma_set_calls;
    uint32_t status_calls;
    uint32_t rx_get_calls;
    uint32_t tx_put_calls;
    uint32_t clear_flags_calls;
    uint32_t wait_poll_calls;
    uint32_t irq_raise_count;
    uint32_t spurious_irq_count;

    bool initialized;
    bool irq_enabled;
    bool txe_ie;
    bool tc_ie;
    bool rxne_ie;
    bool error_ie;
    bool tx_dma;
    bool rx_dma;
    bool loopback;
    bool rx_overflow;
    bool tx_overflow;

    uint32_t status_flags;
    uint32_t last_cleared_mask;
    uint32_t last_baud;
    uint16_t last_brr;
    uint8_t last_presc_code;
    mdrv_uart_format_t last_format;
    size_t rx_count;
    size_t tx_count;
} mdrv_fake_uart_stats_t;

void mdrv_fake_uart_reset(void);
bool mdrv_fake_uart_set_clock_hz(mdrv_uart_id_t id, uint32_t hz);
bool mdrv_fake_uart_push_init_status(mdrv_status_t st);

bool mdrv_fake_uart_inject_rx(mdrv_uart_id_t id, uint8_t byte, uint32_t err_pstat_mask);
bool mdrv_fake_uart_inject_flags(mdrv_uart_id_t id, uint32_t pstat_mask);
bool mdrv_fake_uart_set_loopback(mdrv_uart_id_t id, bool enable);
bool mdrv_fake_uart_set_tx_stall_polls(mdrv_uart_id_t id, uint32_t polls);

bool mdrv_fake_uart_script_wait_irq(mdrv_uart_id_t id, uint32_t poll_delay, uint32_t tick_step_ms,
                                    uint32_t pstat_on_fire);
bool mdrv_fake_uart_trigger_irq(mdrv_uart_id_t id);

bool mdrv_fake_uart_get_stats(mdrv_uart_id_t id, mdrv_fake_uart_stats_t *out);
size_t mdrv_fake_uart_tx_copy(mdrv_uart_id_t id, uint8_t *out, size_t max_len);
void mdrv_fake_uart_tx_clear(mdrv_uart_id_t id);

#ifdef __cplusplus
}
#endif

#endif /* MDRV_FAKE_UART_PORT_H */
