#ifndef MDRV_SHADOW_STM32F103XB_H
#define MDRV_SHADOW_STM32F103XB_H

/* Shadow CMSIS device header for host register-shim tests (STM32F103xB).
 * Layouts, bit positions, and IRQn values mirror third_party/cmsis_device_f1/Include/stm32f103xb.h.
 * Peripheral *_BASE macros resolve to host RAM inside g_mdrv_shadow_f1.
 */
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef __IO
#define __IO volatile
#endif

typedef enum {
    DMA1_Channel1_IRQn = 11,
    DMA1_Channel2_IRQn = 12,
    DMA1_Channel3_IRQn = 13,
    DMA1_Channel4_IRQn = 14,
    DMA1_Channel5_IRQn = 15,
    DMA1_Channel6_IRQn = 16,
    DMA1_Channel7_IRQn = 17,
    USART1_IRQn = 37,
    USART2_IRQn = 38,
    USART3_IRQn = 39
} IRQn_Type;

typedef struct {
    __IO uint32_t CR;
    __IO uint32_t CFGR;
    __IO uint32_t CIR;
    __IO uint32_t APB2RSTR;
    __IO uint32_t APB1RSTR;
    __IO uint32_t AHBENR;
    __IO uint32_t APB2ENR;
    __IO uint32_t APB1ENR;
    __IO uint32_t BDCR;
    __IO uint32_t CSR;
} RCC_TypeDef;

typedef struct {
    __IO uint32_t ISR;
    __IO uint32_t IFCR;
} DMA_TypeDef;

typedef struct {
    __IO uint32_t CCR;
    __IO uint32_t CNDTR;
    __IO uint32_t CPAR;
    __IO uint32_t CMAR;
} DMA_Channel_TypeDef;

typedef struct {
    __IO uint32_t SR;
    __IO uint32_t DR;
    __IO uint32_t BRR;
    __IO uint32_t CR1;
    __IO uint32_t CR2;
    __IO uint32_t CR3;
    __IO uint32_t GTPR;
} USART_TypeDef;

typedef struct {
    RCC_TypeDef rcc;
    DMA_TypeDef dma1;
    DMA_Channel_TypeDef dma1_ch[7];
    USART_TypeDef usart[3]; /* [0]=USART1, [1]=USART2, [2]=USART3 */
} mdrv_shadow_f1_bank_t;

extern mdrv_shadow_f1_bank_t g_mdrv_shadow_f1;

#define RCC_BASE           ((uintptr_t)(&g_mdrv_shadow_f1.rcc))
#define DMA1_BASE          ((uintptr_t)(&g_mdrv_shadow_f1.dma1))
#define DMA1_Channel1_BASE ((uintptr_t)(&g_mdrv_shadow_f1.dma1_ch[0]))
#define DMA1_Channel2_BASE ((uintptr_t)(&g_mdrv_shadow_f1.dma1_ch[1]))
#define DMA1_Channel3_BASE ((uintptr_t)(&g_mdrv_shadow_f1.dma1_ch[2]))
#define DMA1_Channel4_BASE ((uintptr_t)(&g_mdrv_shadow_f1.dma1_ch[3]))
#define DMA1_Channel5_BASE ((uintptr_t)(&g_mdrv_shadow_f1.dma1_ch[4]))
#define DMA1_Channel6_BASE ((uintptr_t)(&g_mdrv_shadow_f1.dma1_ch[5]))
#define DMA1_Channel7_BASE ((uintptr_t)(&g_mdrv_shadow_f1.dma1_ch[6]))
#define USART1_BASE        ((uintptr_t)(&g_mdrv_shadow_f1.usart[0]))
#define USART2_BASE        ((uintptr_t)(&g_mdrv_shadow_f1.usart[1]))
#define USART3_BASE        ((uintptr_t)(&g_mdrv_shadow_f1.usart[2]))

#define RCC           (&g_mdrv_shadow_f1.rcc)
#define DMA1          (&g_mdrv_shadow_f1.dma1)
#define DMA1_Channel1 (&g_mdrv_shadow_f1.dma1_ch[0])
#define DMA1_Channel2 (&g_mdrv_shadow_f1.dma1_ch[1])
#define DMA1_Channel3 (&g_mdrv_shadow_f1.dma1_ch[2])
#define DMA1_Channel4 (&g_mdrv_shadow_f1.dma1_ch[3])
#define DMA1_Channel5 (&g_mdrv_shadow_f1.dma1_ch[4])
#define DMA1_Channel6 (&g_mdrv_shadow_f1.dma1_ch[5])
#define DMA1_Channel7 (&g_mdrv_shadow_f1.dma1_ch[6])
#define USART1        (&g_mdrv_shadow_f1.usart[0])
#define USART2        (&g_mdrv_shadow_f1.usart[1])
#define USART3        (&g_mdrv_shadow_f1.usart[2])

/* RCC bit positions & masks (RM0008 §7.3.4-§7.3.8) */
#define RCC_APB2RSTR_AFIORST_Pos   (0U)
#define RCC_APB2RSTR_IOPARST_Pos   (2U)
#define RCC_APB2RSTR_IOPBRST_Pos   (3U)
#define RCC_APB2RSTR_IOPCRST_Pos   (4U)
#define RCC_APB2RSTR_IOPDRST_Pos   (5U)
#define RCC_APB2RSTR_IOPERST_Pos   (6U)
#define RCC_APB2RSTR_SPI1RST_Pos   (12U)
#define RCC_APB2RSTR_USART1RST_Pos (14U)

#define RCC_APB1RSTR_SPI2RST_Pos   (14U)
#define RCC_APB1RSTR_USART2RST_Pos (17U)
#define RCC_APB1RSTR_USART3RST_Pos (18U)
#define RCC_APB1RSTR_I2C1RST_Pos   (21U)
#define RCC_APB1RSTR_I2C2RST_Pos   (22U)
#define RCC_APB1RSTR_CAN1RST_Pos   (25U)

#define RCC_AHBENR_DMA1EN_Pos (0U)

#define RCC_APB2ENR_AFIOEN_Pos   (0U)
#define RCC_APB2ENR_IOPAEN_Pos   (2U)
#define RCC_APB2ENR_IOPBEN_Pos   (3U)
#define RCC_APB2ENR_IOPCEN_Pos   (4U)
#define RCC_APB2ENR_IOPDEN_Pos   (5U)
#define RCC_APB2ENR_IOPEEN_Pos   (6U)
#define RCC_APB2ENR_SPI1EN_Pos   (12U)
#define RCC_APB2ENR_USART1EN_Pos (14U)

#define RCC_APB1ENR_SPI2EN_Pos   (14U)
#define RCC_APB1ENR_USART2EN_Pos (17U)
#define RCC_APB1ENR_USART3EN_Pos (18U)
#define RCC_APB1ENR_I2C1EN_Pos   (21U)
#define RCC_APB1ENR_I2C2EN_Pos   (22U)
#define RCC_APB1ENR_CAN1EN_Pos   (25U)

/* DMA1 ISR/IFCR/CCR bit definitions (RM0008 §13.4) */
#define DMA_ISR_GIF1_Pos  (0U)
#define DMA_ISR_TCIF1_Pos (1U)
#define DMA_ISR_HTIF1_Pos (2U)
#define DMA_ISR_TEIF1_Pos (3U)
#define DMA_ISR_GIF2_Pos  (4U)
#define DMA_ISR_TCIF2_Pos (5U)
#define DMA_ISR_HTIF2_Pos (6U)
#define DMA_ISR_TEIF2_Pos (7U)
#define DMA_ISR_GIF3_Pos  (8U)
#define DMA_ISR_TCIF3_Pos (9U)
#define DMA_ISR_HTIF3_Pos (10U)
#define DMA_ISR_TEIF3_Pos (11U)
#define DMA_ISR_GIF4_Pos  (12U)
#define DMA_ISR_TCIF4_Pos (13U)
#define DMA_ISR_HTIF4_Pos (14U)
#define DMA_ISR_TEIF4_Pos (15U)
#define DMA_ISR_GIF5_Pos  (16U)
#define DMA_ISR_TCIF5_Pos (17U)
#define DMA_ISR_HTIF5_Pos (18U)
#define DMA_ISR_TEIF5_Pos (19U)
#define DMA_ISR_GIF6_Pos  (20U)
#define DMA_ISR_TCIF6_Pos (21U)
#define DMA_ISR_HTIF6_Pos (22U)
#define DMA_ISR_TEIF6_Pos (23U)
#define DMA_ISR_GIF7_Pos  (24U)
#define DMA_ISR_TCIF7_Pos (25U)
#define DMA_ISR_HTIF7_Pos (26U)
#define DMA_ISR_TEIF7_Pos (27U)

#define DMA_ISR_GIF1_Msk  (0x1UL << DMA_ISR_GIF1_Pos)
#define DMA_ISR_TCIF1_Msk (0x1UL << DMA_ISR_TCIF1_Pos)
#define DMA_ISR_HTIF1_Msk (0x1UL << DMA_ISR_HTIF1_Pos)
#define DMA_ISR_TEIF1_Msk (0x1UL << DMA_ISR_TEIF1_Pos)

#define DMA_IFCR_CGIF1_Pos  (0U)
#define DMA_IFCR_CTCIF1_Pos (1U)
#define DMA_IFCR_CHTIF1_Pos (2U)
#define DMA_IFCR_CTEIF1_Pos (3U)

#define DMA_IFCR_CGIF1_Msk  (0x1UL << DMA_IFCR_CGIF1_Pos)
#define DMA_IFCR_CTCIF1_Msk (0x1UL << DMA_IFCR_CTCIF1_Pos)
#define DMA_IFCR_CHTIF1_Msk (0x1UL << DMA_IFCR_CHTIF1_Pos)
#define DMA_IFCR_CTEIF1_Msk (0x1UL << DMA_IFCR_CTEIF1_Pos)

#define DMA_CCR_EN_Pos      (0U)
#define DMA_CCR_EN_Msk      (0x1UL << DMA_CCR_EN_Pos)
#define DMA_CCR_EN          DMA_CCR_EN_Msk
#define DMA_CCR_TCIE_Pos    (1U)
#define DMA_CCR_TCIE_Msk    (0x1UL << DMA_CCR_TCIE_Pos)
#define DMA_CCR_TCIE        DMA_CCR_TCIE_Msk
#define DMA_CCR_HTIE_Pos    (2U)
#define DMA_CCR_HTIE_Msk    (0x1UL << DMA_CCR_HTIE_Pos)
#define DMA_CCR_HTIE        DMA_CCR_HTIE_Msk
#define DMA_CCR_TEIE_Pos    (3U)
#define DMA_CCR_TEIE_Msk    (0x1UL << DMA_CCR_TEIE_Pos)
#define DMA_CCR_TEIE        DMA_CCR_TEIE_Msk
#define DMA_CCR_DIR_Pos     (4U)
#define DMA_CCR_DIR_Msk     (0x1UL << DMA_CCR_DIR_Pos)
#define DMA_CCR_DIR         DMA_CCR_DIR_Msk
#define DMA_CCR_CIRC_Pos    (5U)
#define DMA_CCR_CIRC_Msk    (0x1UL << DMA_CCR_CIRC_Pos)
#define DMA_CCR_CIRC        DMA_CCR_CIRC_Msk
#define DMA_CCR_PINC_Pos    (6U)
#define DMA_CCR_PINC_Msk    (0x1UL << DMA_CCR_PINC_Pos)
#define DMA_CCR_PINC        DMA_CCR_PINC_Msk
#define DMA_CCR_MINC_Pos    (7U)
#define DMA_CCR_MINC_Msk    (0x1UL << DMA_CCR_MINC_Pos)
#define DMA_CCR_MINC        DMA_CCR_MINC_Msk
#define DMA_CCR_PSIZE_Pos   (8U)
#define DMA_CCR_PSIZE_Msk   (0x3UL << DMA_CCR_PSIZE_Pos)
#define DMA_CCR_MSIZE_Pos   (10U)
#define DMA_CCR_MSIZE_Msk   (0x3UL << DMA_CCR_MSIZE_Pos)
#define DMA_CCR_PL_Pos      (12U)
#define DMA_CCR_PL_Msk      (0x3UL << DMA_CCR_PL_Pos)
#define DMA_CCR_MEM2MEM_Pos (14U)
#define DMA_CCR_MEM2MEM_Msk (0x1UL << DMA_CCR_MEM2MEM_Pos)
#define DMA_CCR_MEM2MEM     DMA_CCR_MEM2MEM_Msk

/* USART v1 bit definitions (RM0008 §27.6; F103 has no OVER8) */
#define USART_SR_PE_Pos   (0U)
#define USART_SR_PE_Msk   (0x1UL << USART_SR_PE_Pos)
#define USART_SR_PE       USART_SR_PE_Msk
#define USART_SR_FE_Pos   (1U)
#define USART_SR_FE_Msk   (0x1UL << USART_SR_FE_Pos)
#define USART_SR_FE       USART_SR_FE_Msk
#define USART_SR_NE_Pos   (2U)
#define USART_SR_NE_Msk   (0x1UL << USART_SR_NE_Pos)
#define USART_SR_NE       USART_SR_NE_Msk
#define USART_SR_ORE_Pos  (3U)
#define USART_SR_ORE_Msk  (0x1UL << USART_SR_ORE_Pos)
#define USART_SR_ORE      USART_SR_ORE_Msk
#define USART_SR_IDLE_Pos (4U)
#define USART_SR_IDLE_Msk (0x1UL << USART_SR_IDLE_Pos)
#define USART_SR_IDLE     USART_SR_IDLE_Msk
#define USART_SR_RXNE_Pos (5U)
#define USART_SR_RXNE_Msk (0x1UL << USART_SR_RXNE_Pos)
#define USART_SR_RXNE     USART_SR_RXNE_Msk
#define USART_SR_TC_Pos   (6U)
#define USART_SR_TC_Msk   (0x1UL << USART_SR_TC_Pos)
#define USART_SR_TC       USART_SR_TC_Msk
#define USART_SR_TXE_Pos  (7U)
#define USART_SR_TXE_Msk  (0x1UL << USART_SR_TXE_Pos)
#define USART_SR_TXE      USART_SR_TXE_Msk
#define USART_SR_LBD_Pos  (8U)
#define USART_SR_LBD_Msk  (0x1UL << USART_SR_LBD_Pos)
#define USART_SR_CTS_Pos  (9U)
#define USART_SR_CTS_Msk  (0x1UL << USART_SR_CTS_Pos)

#define USART_DR_DR_Pos (0U)
#define USART_DR_DR_Msk (0x1FFUL << USART_DR_DR_Pos)

#define USART_CR1_SBK_Pos    (0U)
#define USART_CR1_RWU_Pos    (1U)
#define USART_CR1_RE_Pos     (2U)
#define USART_CR1_RE_Msk     (0x1UL << USART_CR1_RE_Pos)
#define USART_CR1_RE         USART_CR1_RE_Msk
#define USART_CR1_TE_Pos     (3U)
#define USART_CR1_TE_Msk     (0x1UL << USART_CR1_TE_Pos)
#define USART_CR1_TE         USART_CR1_TE_Msk
#define USART_CR1_IDLEIE_Pos (4U)
#define USART_CR1_IDLEIE_Msk (0x1UL << USART_CR1_IDLEIE_Pos)
#define USART_CR1_RXNEIE_Pos (5U)
#define USART_CR1_RXNEIE_Msk (0x1UL << USART_CR1_RXNEIE_Pos)
#define USART_CR1_RXNEIE     USART_CR1_RXNEIE_Msk
#define USART_CR1_TCIE_Pos   (6U)
#define USART_CR1_TCIE_Msk   (0x1UL << USART_CR1_TCIE_Pos)
#define USART_CR1_TCIE       USART_CR1_TCIE_Msk
#define USART_CR1_TXEIE_Pos  (7U)
#define USART_CR1_TXEIE_Msk  (0x1UL << USART_CR1_TXEIE_Pos)
#define USART_CR1_TXEIE      USART_CR1_TXEIE_Msk
#define USART_CR1_PEIE_Pos   (8U)
#define USART_CR1_PEIE_Msk   (0x1UL << USART_CR1_PEIE_Pos)
#define USART_CR1_PS_Pos     (9U)
#define USART_CR1_PS_Msk     (0x1UL << USART_CR1_PS_Pos)
#define USART_CR1_PCE_Pos    (10U)
#define USART_CR1_PCE_Msk    (0x1UL << USART_CR1_PCE_Pos)
#define USART_CR1_WAKE_Pos   (11U)
#define USART_CR1_M_Pos      (12U)
#define USART_CR1_M_Msk      (0x1UL << USART_CR1_M_Pos)
#define USART_CR1_UE_Pos     (13U)
#define USART_CR1_UE_Msk     (0x1UL << USART_CR1_UE_Pos)
#define USART_CR1_UE         USART_CR1_UE_Msk

#define USART_CR2_STOP_Pos (12U)
#define USART_CR2_STOP_Msk (0x3UL << USART_CR2_STOP_Pos)

#define USART_CR3_EIE_Pos   (0U)
#define USART_CR3_EIE_Msk   (0x1UL << USART_CR3_EIE_Pos)
#define USART_CR3_EIE       USART_CR3_EIE_Msk
#define USART_CR3_DMAR_Pos  (6U)
#define USART_CR3_DMAR_Msk  (0x1UL << USART_CR3_DMAR_Pos)
#define USART_CR3_DMAR      USART_CR3_DMAR_Msk
#define USART_CR3_DMAT_Pos  (7U)
#define USART_CR3_DMAT_Msk  (0x1UL << USART_CR3_DMAT_Pos)
#define USART_CR3_DMAT      USART_CR3_DMAT_Msk
#define USART_CR3_RTSE_Pos  (8U)
#define USART_CR3_RTSE_Msk  (0x1UL << USART_CR3_RTSE_Pos)
#define USART_CR3_CTSE_Pos  (9U)
#define USART_CR3_CTSE_Msk  (0x1UL << USART_CR3_CTSE_Pos)
#define USART_CR3_CTSIE_Pos (10U)
#define USART_CR3_CTSIE_Msk (0x1UL << USART_CR3_CTSIE_Pos)

#ifdef __cplusplus
}
#endif

#endif /* MDRV_SHADOW_STM32F103XB_H */
