/* irq_dma.c — H7 DMA1/DMA2 stream interrupt vectors (RM0433 §15 DMA /
 * CMSIS IRQn DMA1_Stream0..7 = 11..17, 47; DMA2_Stream0..4 = 56..60,
 * DMA2_Stream5..7 = 68..70).
 *
 * Each vector forwards (ctrl, stream) to the portable dispatcher. Guarded by
 * MDRV_DMA_DEFINE_IRQ_HANDLERS so applications can supply their own handlers.
 */
#include <stdint.h>

#include "dma/dma_port.h"
#include "mdrv/caps.h"

#if defined(MDRV_DMA_DEFINE_IRQ_HANDLERS) && MDRV_DMA_DEFINE_IRQ_HANDLERS

void mdrv_dma_irq_handler(mdrv_dma_ctrl_t ctrl, uint8_t channel);

void DMA1_Stream0_IRQHandler(void);
void DMA1_Stream1_IRQHandler(void);
void DMA1_Stream2_IRQHandler(void);
void DMA1_Stream3_IRQHandler(void);
void DMA1_Stream4_IRQHandler(void);
void DMA1_Stream5_IRQHandler(void);
void DMA1_Stream6_IRQHandler(void);
void DMA1_Stream7_IRQHandler(void);
void DMA2_Stream0_IRQHandler(void);
void DMA2_Stream1_IRQHandler(void);
void DMA2_Stream2_IRQHandler(void);
void DMA2_Stream3_IRQHandler(void);
void DMA2_Stream4_IRQHandler(void);
void DMA2_Stream5_IRQHandler(void);
void DMA2_Stream6_IRQHandler(void);
void DMA2_Stream7_IRQHandler(void);

void DMA1_Stream0_IRQHandler(void) {
    mdrv_dma_irq_handler(MDRV_DMA1, 0U);
}
void DMA1_Stream1_IRQHandler(void) {
    mdrv_dma_irq_handler(MDRV_DMA1, 1U);
}
void DMA1_Stream2_IRQHandler(void) {
    mdrv_dma_irq_handler(MDRV_DMA1, 2U);
}
void DMA1_Stream3_IRQHandler(void) {
    mdrv_dma_irq_handler(MDRV_DMA1, 3U);
}
void DMA1_Stream4_IRQHandler(void) {
    mdrv_dma_irq_handler(MDRV_DMA1, 4U);
}
void DMA1_Stream5_IRQHandler(void) {
    mdrv_dma_irq_handler(MDRV_DMA1, 5U);
}
void DMA1_Stream6_IRQHandler(void) {
    mdrv_dma_irq_handler(MDRV_DMA1, 6U);
}
void DMA1_Stream7_IRQHandler(void) {
    mdrv_dma_irq_handler(MDRV_DMA1, 7U);
}
void DMA2_Stream0_IRQHandler(void) {
    mdrv_dma_irq_handler(MDRV_DMA2, 0U);
}
void DMA2_Stream1_IRQHandler(void) {
    mdrv_dma_irq_handler(MDRV_DMA2, 1U);
}
void DMA2_Stream2_IRQHandler(void) {
    mdrv_dma_irq_handler(MDRV_DMA2, 2U);
}
void DMA2_Stream3_IRQHandler(void) {
    mdrv_dma_irq_handler(MDRV_DMA2, 3U);
}
void DMA2_Stream4_IRQHandler(void) {
    mdrv_dma_irq_handler(MDRV_DMA2, 4U);
}
void DMA2_Stream5_IRQHandler(void) {
    mdrv_dma_irq_handler(MDRV_DMA2, 5U);
}
void DMA2_Stream6_IRQHandler(void) {
    mdrv_dma_irq_handler(MDRV_DMA2, 6U);
}
void DMA2_Stream7_IRQHandler(void) {
    mdrv_dma_irq_handler(MDRV_DMA2, 7U);
}

#endif /* MDRV_DMA_DEFINE_IRQ_HANDLERS */
