/* uart_v1.c — USART v1 register backend for STM32F411 (USART1, USART2, USART6).
 *
 * USART v1 register model (same IP as F1). v1.0 uses OVER16 only (ADR-0013);
 * the F4 OVER8 bit (RM0383 §19.6.4 CR1 bit 15) is kept 0 and never selected.
 * Family specifics live in the instance table below; the register body is
 * shared with the F1 backend in src/port/common/uart_v1_common.h.
 * Sources:
 *  - RM0383 Rev 4 §19.3.4 (baud generator), §19.6.1 (SR), §19.6.3 (BRR),
 *    §19.6.4 (CR1), §19.6.5 (CR2 STOP), §19.6.6 (CR3 DMA/EIE).
 *  - ES0287 Rev 6 §2.10.2 (PE cleared by writing DR: check RX errors before
 *    starting TX in the same handler), §2.10.1 (IDLE not relied on).
 */
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "mdrv/board.h"
#include "mdrv/caps.h"
#include "mdrv/uart.h"
#include "nvic.h"
#include "port/common/reg.h"
#include "port/common/rcc_periph.h"
#include "uart/uart_port.h"
#include "port/common/uart_v1_common.h"

#if !defined(USART_CR1_OVER8)
#error "STM32F411xE USART v1 must define USART_CR1_OVER8 (RM0383 19.6.4)"
#endif

static const mdrv_uart_v1_inst_t k_uart_v1_instances[] = {
    {MDRV_UART1, (uintptr_t)USART1_BASE, RCC_PERIPH_USART1, (uint32_t)USART1_IRQn},
    {MDRV_UART2, (uintptr_t)USART2_BASE, RCC_PERIPH_USART2, (uint32_t)USART2_IRQn},
    {MDRV_UART6, (uintptr_t)USART6_BASE, RCC_PERIPH_USART6, (uint32_t)USART6_IRQn},
};
#define UART_V1_INSTANCE_COUNT (sizeof(k_uart_v1_instances) / sizeof(k_uart_v1_instances[0]))
static const mdrv_uart_v1_table_t k_uart_v1_table = {k_uart_v1_instances, UART_V1_INSTANCE_COUNT};

_Static_assert(UART_V1_PS_WORDS <= MDRV_UART_PORT_STATE_WORDS,
               "UART v1 backend state exceeds mdrv_uart_port_state_t");

bool mdrv_uart_port_id_valid(mdrv_uart_id_t id) {
    return uart_v1_id_valid(&k_uart_v1_table, id);
}

bool mdrv_uart_port_format_supported(mdrv_uart_format_t fmt) {
    return uart_v1_format_supported(fmt);
}

uint32_t mdrv_uart_port_clock_hz(mdrv_uart_id_t id) {
    return uart_v1_clock_hz(&k_uart_v1_table, id);
}

mdrv_status_t mdrv_uart_port_init(mdrv_uart_port_state_t *ps, mdrv_uart_id_t id,
                                  const mdrv_uart_config_t *cfg, const mdrv_uart_baud_t *baud) {
    return uart_v1_init(&k_uart_v1_table, ps, id, cfg, baud);
}

void mdrv_uart_port_deinit(mdrv_uart_port_state_t *ps) {
    uart_v1_deinit(&k_uart_v1_table, ps);
}

void mdrv_uart_port_irq_enable(mdrv_uart_port_state_t *ps, bool enable) {
    uart_v1_irq_enable(&k_uart_v1_table, ps, enable);
}

void mdrv_uart_port_tx_irq_set(mdrv_uart_port_state_t *ps, bool txe_ie, bool tc_ie) {
    uart_v1_tx_irq_set(&k_uart_v1_table, ps, txe_ie, tc_ie);
}

void mdrv_uart_port_rx_irq_set(mdrv_uart_port_state_t *ps, bool rxne_ie, bool error_ie) {
    uart_v1_rx_irq_set(&k_uart_v1_table, ps, rxne_ie, error_ie);
}

void mdrv_uart_port_dma_set(mdrv_uart_port_state_t *ps, bool tx_dma, bool rx_dma) {
    uart_v1_dma_set(&k_uart_v1_table, ps, tx_dma, rx_dma);
}

uint32_t mdrv_uart_port_status(mdrv_uart_port_state_t *ps) {
    return uart_v1_status(&k_uart_v1_table, ps);
}

uint32_t mdrv_uart_port_rx_get(mdrv_uart_port_state_t *ps) {
    return uart_v1_rx_get(&k_uart_v1_table, ps);
}

void mdrv_uart_port_tx_put(mdrv_uart_port_state_t *ps, uint32_t data) {
    uart_v1_tx_put(&k_uart_v1_table, ps, data);
}

void mdrv_uart_port_clear_flags(mdrv_uart_port_state_t *ps, uint32_t mask) {
    uart_v1_clear_flags(&k_uart_v1_table, ps, mask);
}

uint32_t mdrv_uart_port_dma_addr(mdrv_uart_port_state_t *ps, mdrv_dir_t dir) {
    return uart_v1_dma_addr(&k_uart_v1_table, ps, dir);
}

void mdrv_uart_port_wait_poll(mdrv_uart_port_state_t *ps) {
    uart_v1_wait_poll(ps);
}
