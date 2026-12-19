#ifndef MDRV_BACKEND_TEST_SUPPORT_H
#define MDRV_BACKEND_TEST_SUPPORT_H

/* Shared board/IRQ stubs for real-backend shadow CMSIS tests (QA self-tests).
 * The real src/port/<family> C sources call board_periph_clock_hz() and
 * board_tick_ms(), and their irq_*.c glue calls the portable dispatchers.
 * These definitions record IRQ forwarding without linking dma.c/uart.c. */

#include <stdbool.h>
#include <stdint.h>

#include "mdrv/dma.h"
#include "mdrv/uart.h"

#ifdef __cplusplus
extern "C" {
#endif

void backend_test_reset_irq_log(void);
uint32_t backend_test_dma_irq_count(void);
uint32_t backend_test_uart_irq_count(void);
mdrv_dma_ctrl_t backend_test_last_dma_ctrl(void);
uint8_t backend_test_last_dma_channel(void);
mdrv_uart_id_t backend_test_last_uart_id(void);

#ifdef __cplusplus
}
#endif

#endif /* MDRV_BACKEND_TEST_SUPPORT_H */
