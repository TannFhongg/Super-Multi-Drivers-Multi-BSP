#include <stdint.h>

#include "dma/dma_port.h"
#include "mdrv/caps.h"

/* RM0433 Table 124: RM0433 request lines ordered by instance id - 1. */
static const uint8_t k_rx_req[8] = {41U, 43U, 45U, 63U, 65U, 71U, 79U, 81U};
static const uint8_t k_tx_req[8] = {42U, 44U, 46U, 64U, 66U, 72U, 80U, 82U};

bool mdrv_dma_port_map_uart(mdrv_uart_id_t id, mdrv_dir_t dir, mdrv_dma_route_t *out) {
    if ((out == NULL) || ((dir != MDRV_DIR_TX) && (dir != MDRV_DIR_RX)) ||
        ((uint32_t)id < 1U) || ((uint32_t)id > 8U)) {
        return false;
    }
    uint32_t idx = (uint32_t)id - 1U;
    bool tx = (dir == MDRV_DIR_TX);
    out->ctrl = (idx < 4U) ? MDRV_DMA1 : MDRV_DMA2;
    out->channel = (uint8_t)(((idx % 4U) * 2U) + (tx ? 0U : 1U));
    out->request = tx ? k_tx_req[idx] : k_rx_req[idx];
    return true;
}
