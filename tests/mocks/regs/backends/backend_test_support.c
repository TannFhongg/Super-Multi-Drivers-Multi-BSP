#include "backend_test_support.h"

#include "dma/dma_port.h"
#include "mdrv/board.h"
#include "mdrv_test.h"
#include "uart/uart_port.h"

static uint32_t g_dma_irq_count;
static uint32_t g_uart_irq_count;
static mdrv_dma_ctrl_t g_last_dma_ctrl;
static uint8_t g_last_dma_channel;
static mdrv_uart_id_t g_last_uart_id;

void backend_test_reset_irq_log(void) {
    g_dma_irq_count = 0U;
    g_uart_irq_count = 0U;
    g_last_dma_ctrl = MDRV_DMA1;
    g_last_dma_channel = 0U;
    g_last_uart_id = (mdrv_uart_id_t)0;
}

uint32_t backend_test_dma_irq_count(void) {
    return g_dma_irq_count;
}

uint32_t backend_test_uart_irq_count(void) {
    return g_uart_irq_count;
}

mdrv_dma_ctrl_t backend_test_last_dma_ctrl(void) {
    return g_last_dma_ctrl;
}

uint8_t backend_test_last_dma_channel(void) {
    return g_last_dma_channel;
}

mdrv_uart_id_t backend_test_last_uart_id(void) {
    return g_last_uart_id;
}

void mdrv_dma_irq_handler(mdrv_dma_ctrl_t ctrl, uint8_t channel) {
    g_dma_irq_count++;
    g_last_dma_ctrl = ctrl;
    g_last_dma_channel = channel;
}

void mdrv_uart_irq_handler(mdrv_uart_id_t id) {
    g_uart_irq_count++;
    g_last_uart_id = id;
}

uint32_t board_tick_ms(void) {
    return mdrv_test_tick_poll_ms();
}

uint32_t board_periph_clock_hz(mdrv_periph_t p, uint8_t instance) {
    if (p != MDRV_PERIPH_UART) {
        return 0U;
    }
#if defined(MDRV_FAMILY_F1) && MDRV_FAMILY_F1
    if (instance == 1U) {
        return 72000000U;
    }
    if ((instance == 2U) || (instance == 3U)) {
        return 36000000U;
    }
    return 0U;
#elif defined(MDRV_FAMILY_F4) && MDRV_FAMILY_F4
    if ((instance == 1U) || (instance == 6U)) {
        return 100000000U;
    }
    if (instance == 2U) {
        return 50000000U;
    }
    return 0U;
#else
    if ((instance >= 1U) && (instance <= 8U)) {
        return 120000000U;
    }
    return 0U;
#endif
}
