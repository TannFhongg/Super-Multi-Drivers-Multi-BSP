#ifndef MDRV_SHADOW_F4_H
#define MDRV_SHADOW_F4_H

#include "mdrv_shadow_common.h"
#include "stm32f411xe.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MDRV_SHADOW_F4_USART_COUNT    3U /* 0=USART1, 1=USART2, 2=USART6 */
#define MDRV_SHADOW_F4_DMA_CTRL_COUNT 2U /* 0=DMA1, 1=DMA2 */
#define MDRV_SHADOW_F4_DMA_STREAM_MAX 8U /* streams 0..7 */

void mdrv_shadow_f4_reset(void);
void mdrv_shadow_f4_attach(void);

bool mdrv_shadow_f4_uart_clock_enabled(uint32_t uart_idx);
bool mdrv_shadow_f4_dma_clock_enabled(uint32_t ctrl_idx);

bool mdrv_shadow_f4_uart_inject_rx(uint32_t uart_idx, uint8_t byte, uint8_t err_flags);
bool mdrv_shadow_f4_uart_inject_ore(uint32_t uart_idx);
bool mdrv_shadow_f4_uart_inject_idle(uint32_t uart_idx);
void mdrv_shadow_f4_uart_set_loopback(uint32_t uart_idx, bool enable);
void mdrv_shadow_f4_uart_set_tx_stall(uint32_t uart_idx, uint32_t polls);

const mdrv_shadow_uart_ctl_t *mdrv_shadow_f4_uart_ctl(uint32_t uart_idx);
const mdrv_shadow_dma_ctl_t *mdrv_shadow_f4_dma_ctl(uint32_t ctrl_idx, uint32_t stream_idx);

void mdrv_shadow_f4_dma_set_en_clear_delay(uint32_t ctrl_idx, uint32_t stream_idx, uint32_t polls);
bool mdrv_shadow_f4_dma_inject_error(uint32_t ctrl_idx, uint32_t stream_idx, uint32_t flag_mask);
bool mdrv_shadow_f4_dma_bind_mem(uint32_t ctrl_idx, uint32_t stream_idx, uint8_t *buf, size_t len);
bool mdrv_shadow_f4_dma_bind_mem2mem(uint32_t ctrl_idx, uint32_t stream_idx, const uint8_t *src,
                                     uint8_t *dst, size_t len);
bool mdrv_shadow_f4_dma_bind_uart(uint32_t ctrl_idx, uint32_t stream_idx, uint32_t uart_idx);
bool mdrv_shadow_f4_dma_step(uint32_t ctrl_idx, uint32_t stream_idx, size_t max_bytes);

#ifdef __cplusplus
}
#endif

#endif /* MDRV_SHADOW_F4_H */
