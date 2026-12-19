/* dma_map_f4.c — static DMA request map for STM32F411 (RM0383 Rev 4 §9.3.3
 * Tables 27 and 28). Each stream selects a request channel through
 * DMA_SxCR.CHSEL[2:0] = cfg.request; cfg.channel = stream 0..7. Only one
 * channel per stream may be active (conflict detection is per stream).
 * MEM2MEM is DMA2-only (RM0383 §9.3.6).
 *
 * Chosen routes (one valid (ctrl, stream, CHSEL) per direction):
 *   USART1 TX: DMA2 Stream 7 CHSEL 4 (Table 28, ch4/stream7)
 *   USART1 RX: DMA2 Stream 2 CHSEL 4 (Table 28, ch4/stream2)
 *   USART2 TX: DMA1 Stream 6 CHSEL 4 (Table 27, ch4/stream6)
 *   USART2 RX: DMA1 Stream 5 CHSEL 4 (Table 27, ch4/stream5)
 *   USART6 TX: DMA2 Stream 6 CHSEL 5 (Table 28, ch5/stream6)
 *   USART6 RX: DMA2 Stream 1 CHSEL 5 (Table 28, ch5/stream1)
 */
#include <stdint.h>

#include "dma/dma_port.h"
#include "mdrv/caps.h"

bool mdrv_dma_port_map_uart(mdrv_uart_id_t id, mdrv_dir_t dir, mdrv_dma_route_t *out) {
    if ((out == NULL) || ((dir != MDRV_DIR_TX) && (dir != MDRV_DIR_RX))) {
        return false;
    }
    bool tx = (dir == MDRV_DIR_TX);
    switch (id) {
    case MDRV_UART1:
        out->ctrl = MDRV_DMA2;
        out->channel = (uint8_t)(tx ? 7U : 2U);
        out->request = 4U;
        return true;
    case MDRV_UART2:
        out->ctrl = MDRV_DMA1;
        out->channel = (uint8_t)(tx ? 6U : 5U);
        out->request = 4U;
        return true;
    case MDRV_UART6:
        out->ctrl = MDRV_DMA2;
        out->channel = (uint8_t)(tx ? 6U : 1U);
        out->request = 5U;
        return true;
    default:
        return false;
    }
}
