/* dma_map_f1.c — static DMA1 request map for STM32F103 (RM0008 Rev 21
 * §13.3.7 Table 78, §13.3.2). F1 has no DMAMUX: each peripheral TX/RX request
 * is hard-wired to one DMA1 channel. Only one request per channel may be
 * enabled at a time. STM32F103C8 (medium-density) has DMA1 only (no DMA2).
 *
 * Table 78 rows used here (verified from the PDF text):
 *   Channel 2: SPI1_RX, USART3_TX
 *   Channel 3: SPI1_TX, USART3_RX
 *   Channel 4: SPI2/I2S2_RX, USART1_TX, I2C2_TX
 *   Channel 5: SPI2/I2S2_TX, USART1_RX, I2C2_RX
 *   Channel 6: USART2_RX, I2C1_TX
 *   Channel 7: USART2_TX, I2C1_RX
 */
#include <stdint.h>

#include "dma/dma_port.h"
#include "mdrv/caps.h"

bool mdrv_dma_port_map_uart(mdrv_uart_id_t id, mdrv_dir_t dir, mdrv_dma_route_t *out) {
    if ((out == NULL) || ((dir != MDRV_DIR_TX) && (dir != MDRV_DIR_RX))) {
        return false;
    }
    bool tx = (dir == MDRV_DIR_TX);
    uint8_t ch = 0U;
    switch (id) {
    case MDRV_UART1:
        ch = (uint8_t)(tx ? 4U : 5U);
        break;
    case MDRV_UART2:
        ch = (uint8_t)(tx ? 7U : 6U);
        break;
    case MDRV_UART3:
        ch = (uint8_t)(tx ? 2U : 3U);
        break;
    default:
        return false;
    }
    out->ctrl = MDRV_DMA1;
    out->channel = ch;
    out->request = 0U;
    return true;
}
