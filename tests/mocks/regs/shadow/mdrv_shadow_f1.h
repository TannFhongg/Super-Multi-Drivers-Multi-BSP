#ifndef MDRV_SHADOW_F1_H
#define MDRV_SHADOW_F1_H

#include "mdrv_shadow_common.h"
#include "stm32f103xb.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MDRV_SHADOW_F1_USART_COUNT 3U /* 0=USART1, 1=USART2, 2=USART3 */
#define MDRV_SHADOW_F1_DMA_CH_MAX  7U /* DMA1 channels 1..7 -> index 0..6 */

void mdrv_shadow_f1_reset(void);
void mdrv_shadow_f1_attach(void);

bool mdrv_shadow_f1_uart_clock_enabled(uint32_t uart_idx);
bool mdrv_shadow_f1_dma1_clock_enabled(void);

bool mdrv_shadow_f1_uart_inject_rx(uint32_t uart_idx, uint8_t byte, uint8_t err_flags);
bool mdrv_shadow_f1_uart_inject_ore(uint32_t uart_idx);
bool mdrv_shadow_f1_uart_inject_idle(uint32_t uart_idx);
void mdrv_shadow_f1_uart_set_loopback(uint32_t uart_idx, bool enable);
void mdrv_shadow_f1_uart_set_tx_stall(uint32_t uart_idx, uint32_t polls);

const mdrv_shadow_uart_ctl_t *mdrv_shadow_f1_uart_ctl(uint32_t uart_idx);
const mdrv_shadow_dma_ctl_t *mdrv_shadow_f1_dma_ctl(uint32_t ch_idx);
uint32_t mdrv_shadow_f1_cgif_while_active_count(uint32_t ch_idx);

void mdrv_shadow_f1_dma_set_en_clear_delay(uint32_t ch_idx, uint32_t polls);
bool mdrv_shadow_f1_dma_inject_error(uint32_t ch_idx);
bool mdrv_shadow_f1_dma_bind_mem(uint32_t ch_idx, uint8_t *buf, size_t len);
bool mdrv_shadow_f1_dma_bind_mem2mem(uint32_t ch_idx, const uint8_t *src, uint8_t *dst,
                                     size_t len);
bool mdrv_shadow_f1_dma_bind_uart(uint32_t ch_idx, uint32_t uart_idx);
bool mdrv_shadow_f1_dma_step(uint32_t ch_idx, size_t max_bytes);

#ifdef __cplusplus
}
#endif

#endif /* MDRV_SHADOW_F1_H */
