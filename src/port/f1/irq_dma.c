/* irq_dma.c — F1 DMA1 channel interrupt vector glue (RM0008 §11.1 /
 * CMSIS IRQn DMA1_Channel1_IRQn..DMA1_Channel7_IRQn = 11..17).
 *
 * Each vector forwards (ctrl = MDRV_DMA1, raw channel 1..7) to the portable
 * dispatcher; the handler bodies are thin and never call blocking code.
 * Guarded by MDRV_DMA_DEFINE_IRQ_HANDLERS so applications can provide their
 * own handlers that call mdrv_dma_irq_handler().
 */
#include <stdint.h>

#include "dma/dma_port.h"
#include "mdrv/caps.h"

#if defined(MDRV_DMA_DEFINE_IRQ_HANDLERS) && MDRV_DMA_DEFINE_IRQ_HANDLERS

void mdrv_dma_irq_handler(mdrv_dma_ctrl_t ctrl, uint8_t channel);

void DMA1_Channel1_IRQHandler(void);
void DMA1_Channel2_IRQHandler(void);
void DMA1_Channel3_IRQHandler(void);
void DMA1_Channel4_IRQHandler(void);
void DMA1_Channel5_IRQHandler(void);
void DMA1_Channel6_IRQHandler(void);
void DMA1_Channel7_IRQHandler(void);

void DMA1_Channel1_IRQHandler(void) {
    mdrv_dma_irq_handler(MDRV_DMA1, 1U);
}
void DMA1_Channel2_IRQHandler(void) {
    mdrv_dma_irq_handler(MDRV_DMA1, 2U);
}
void DMA1_Channel3_IRQHandler(void) {
    mdrv_dma_irq_handler(MDRV_DMA1, 3U);
}
void DMA1_Channel4_IRQHandler(void) {
    mdrv_dma_irq_handler(MDRV_DMA1, 4U);
}
void DMA1_Channel5_IRQHandler(void) {
    mdrv_dma_irq_handler(MDRV_DMA1, 5U);
}
void DMA1_Channel6_IRQHandler(void) {
    mdrv_dma_irq_handler(MDRV_DMA1, 6U);
}
void DMA1_Channel7_IRQHandler(void) {
    mdrv_dma_irq_handler(MDRV_DMA1, 7U);
}

#endif /* MDRV_DMA_DEFINE_IRQ_HANDLERS */
