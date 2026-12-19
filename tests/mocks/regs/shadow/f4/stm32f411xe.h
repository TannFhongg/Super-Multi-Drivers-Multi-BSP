#ifndef MDRV_SHADOW_STM32F411XE_H
#define MDRV_SHADOW_STM32F411XE_H

/* Shadow CMSIS device header for host register-shim tests (STM32F411xE).
 * Layouts, bit positions, and IRQn values mirror third_party/cmsis_device_f4/Include/stm32f411xe.h.
 * Peripheral *_BASE macros resolve to host RAM inside g_mdrv_shadow_f4.
 */
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef __IO
#define __IO volatile
#endif

typedef enum {
    DMA1_Stream0_IRQn = 11,
    DMA1_Stream1_IRQn = 12,
    DMA1_Stream2_IRQn = 13,
    DMA1_Stream3_IRQn = 14,
    DMA1_Stream4_IRQn = 15,
    DMA1_Stream5_IRQn = 16,
    DMA1_Stream6_IRQn = 17,
    USART1_IRQn = 37,
    USART2_IRQn = 38,
    DMA1_Stream7_IRQn = 47,
    DMA2_Stream0_IRQn = 56,
    DMA2_Stream1_IRQn = 57,
    DMA2_Stream2_IRQn = 58,
    DMA2_Stream3_IRQn = 59,
    DMA2_Stream4_IRQn = 60,
    DMA2_Stream5_IRQn = 68,
    DMA2_Stream6_IRQn = 69,
    DMA2_Stream7_IRQn = 70,
    USART6_IRQn = 71
} IRQn_Type;

typedef struct {
    __IO uint32_t CR;
    __IO uint32_t PLLCFGR;
    __IO uint32_t CFGR;
    __IO uint32_t CIR;
    __IO uint32_t AHB1RSTR;
    __IO uint32_t AHB2RSTR;
    __IO uint32_t AHB3RSTR;
    uint32_t RESERVED0;
    __IO uint32_t APB1RSTR;
    __IO uint32_t APB2RSTR;
    uint32_t RESERVED1[2];
    __IO uint32_t AHB1ENR;
    __IO uint32_t AHB2ENR;
    __IO uint32_t AHB3ENR;
    uint32_t RESERVED2;
    __IO uint32_t APB1ENR;
    __IO uint32_t APB2ENR;
    uint32_t RESERVED3[2];
    __IO uint32_t AHB1LPENR;
    __IO uint32_t AHB2LPENR;
    __IO uint32_t AHB3LPENR;
    uint32_t RESERVED4;
    __IO uint32_t APB1LPENR;
    __IO uint32_t APB2LPENR;
    uint32_t RESERVED5[2];
    __IO uint32_t BDCR;
    __IO uint32_t CSR;
    uint32_t RESERVED6[2];
    __IO uint32_t SSCGR;
    __IO uint32_t PLLI2SCFGR;
    uint32_t RESERVED7[1];
    __IO uint32_t DCKCFGR;
} RCC_TypeDef;

typedef struct {
    __IO uint32_t LISR;
    __IO uint32_t HISR;
    __IO uint32_t LIFCR;
    __IO uint32_t HIFCR;
} DMA_TypeDef;

typedef struct {
    __IO uint32_t CR;
    __IO uint32_t NDTR;
    __IO uint32_t PAR;
    __IO uint32_t M0AR;
    __IO uint32_t M1AR;
    __IO uint32_t FCR;
} DMA_Stream_TypeDef;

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
    DMA_TypeDef dma[2];
    DMA_Stream_TypeDef dma_stream[2][8];
    USART_TypeDef usart[3]; /* [0]=USART1, [1]=USART2, [2]=USART6 */
} mdrv_shadow_f4_bank_t;

extern mdrv_shadow_f4_bank_t g_mdrv_shadow_f4;

#define RCC_BASE          ((uintptr_t)(&g_mdrv_shadow_f4.rcc))
#define DMA1_BASE         ((uintptr_t)(&g_mdrv_shadow_f4.dma[0]))
#define DMA2_BASE         ((uintptr_t)(&g_mdrv_shadow_f4.dma[1]))
#define DMA1_Stream0_BASE ((uintptr_t)(&g_mdrv_shadow_f4.dma_stream[0][0]))
#define DMA1_Stream1_BASE ((uintptr_t)(&g_mdrv_shadow_f4.dma_stream[0][1]))
#define DMA1_Stream2_BASE ((uintptr_t)(&g_mdrv_shadow_f4.dma_stream[0][2]))
#define DMA1_Stream3_BASE ((uintptr_t)(&g_mdrv_shadow_f4.dma_stream[0][3]))
#define DMA1_Stream4_BASE ((uintptr_t)(&g_mdrv_shadow_f4.dma_stream[0][4]))
#define DMA1_Stream5_BASE ((uintptr_t)(&g_mdrv_shadow_f4.dma_stream[0][5]))
#define DMA1_Stream6_BASE ((uintptr_t)(&g_mdrv_shadow_f4.dma_stream[0][6]))
#define DMA1_Stream7_BASE ((uintptr_t)(&g_mdrv_shadow_f4.dma_stream[0][7]))
#define DMA2_Stream0_BASE ((uintptr_t)(&g_mdrv_shadow_f4.dma_stream[1][0]))
#define DMA2_Stream1_BASE ((uintptr_t)(&g_mdrv_shadow_f4.dma_stream[1][1]))
#define DMA2_Stream2_BASE ((uintptr_t)(&g_mdrv_shadow_f4.dma_stream[1][2]))
#define DMA2_Stream3_BASE ((uintptr_t)(&g_mdrv_shadow_f4.dma_stream[1][3]))
#define DMA2_Stream4_BASE ((uintptr_t)(&g_mdrv_shadow_f4.dma_stream[1][4]))
#define DMA2_Stream5_BASE ((uintptr_t)(&g_mdrv_shadow_f4.dma_stream[1][5]))
#define DMA2_Stream6_BASE ((uintptr_t)(&g_mdrv_shadow_f4.dma_stream[1][6]))
#define DMA2_Stream7_BASE ((uintptr_t)(&g_mdrv_shadow_f4.dma_stream[1][7]))
#define USART1_BASE       ((uintptr_t)(&g_mdrv_shadow_f4.usart[0]))
#define USART2_BASE       ((uintptr_t)(&g_mdrv_shadow_f4.usart[1]))
#define USART6_BASE       ((uintptr_t)(&g_mdrv_shadow_f4.usart[2]))

#define RCC          (&g_mdrv_shadow_f4.rcc)
#define DMA1         (&g_mdrv_shadow_f4.dma[0])
#define DMA2         (&g_mdrv_shadow_f4.dma[1])
#define DMA1_Stream0 (&g_mdrv_shadow_f4.dma_stream[0][0])
#define DMA1_Stream1 (&g_mdrv_shadow_f4.dma_stream[0][1])
#define DMA1_Stream2 (&g_mdrv_shadow_f4.dma_stream[0][2])
#define DMA1_Stream3 (&g_mdrv_shadow_f4.dma_stream[0][3])
#define DMA1_Stream4 (&g_mdrv_shadow_f4.dma_stream[0][4])
#define DMA1_Stream5 (&g_mdrv_shadow_f4.dma_stream[0][5])
#define DMA1_Stream6 (&g_mdrv_shadow_f4.dma_stream[0][6])
#define DMA1_Stream7 (&g_mdrv_shadow_f4.dma_stream[0][7])
#define DMA2_Stream0 (&g_mdrv_shadow_f4.dma_stream[1][0])
#define DMA2_Stream1 (&g_mdrv_shadow_f4.dma_stream[1][1])
#define DMA2_Stream2 (&g_mdrv_shadow_f4.dma_stream[1][2])
#define DMA2_Stream3 (&g_mdrv_shadow_f4.dma_stream[1][3])
#define DMA2_Stream4 (&g_mdrv_shadow_f4.dma_stream[1][4])
#define DMA2_Stream5 (&g_mdrv_shadow_f4.dma_stream[1][5])
#define DMA2_Stream6 (&g_mdrv_shadow_f4.dma_stream[1][6])
#define DMA2_Stream7 (&g_mdrv_shadow_f4.dma_stream[1][7])
#define USART1       (&g_mdrv_shadow_f4.usart[0])
#define USART2       (&g_mdrv_shadow_f4.usart[1])
#define USART6       (&g_mdrv_shadow_f4.usart[2])

/* RCC bit positions (RM0383 §6.3.5-§6.3.12) */
#define RCC_AHB1RSTR_GPIOARST_Pos  (0U)
#define RCC_AHB1RSTR_GPIOBRST_Pos  (1U)
#define RCC_AHB1RSTR_GPIOCRST_Pos  (2U)
#define RCC_AHB1RSTR_GPIODRST_Pos  (3U)
#define RCC_AHB1RSTR_GPIOERST_Pos  (4U)
#define RCC_AHB1RSTR_GPIOHRST_Pos  (7U)
#define RCC_AHB1RSTR_DMA1RST_Pos   (21U)
#define RCC_AHB1RSTR_DMA2RST_Pos   (22U)
#define RCC_APB1RSTR_SPI2RST_Pos   (14U)
#define RCC_APB1RSTR_SPI3RST_Pos   (15U)
#define RCC_APB1RSTR_USART2RST_Pos (17U)
#define RCC_APB1RSTR_I2C1RST_Pos   (21U)
#define RCC_APB1RSTR_I2C2RST_Pos   (22U)
#define RCC_APB1RSTR_I2C3RST_Pos   (23U)
#define RCC_APB2RSTR_USART1RST_Pos (4U)
#define RCC_APB2RSTR_USART6RST_Pos (5U)
#define RCC_APB2RSTR_SPI1RST_Pos   (12U)
#define RCC_APB2RSTR_SPI4RST_Pos   (13U)
#define RCC_APB2RSTR_SYSCFGRST_Pos (14U)
#define RCC_APB2RSTR_SPI5RST_Pos   (20U)

#define RCC_AHB1ENR_GPIOAEN_Pos  (0U)
#define RCC_AHB1ENR_GPIOBEN_Pos  (1U)
#define RCC_AHB1ENR_GPIOCEN_Pos  (2U)
#define RCC_AHB1ENR_GPIODEN_Pos  (3U)
#define RCC_AHB1ENR_GPIOEEN_Pos  (4U)
#define RCC_AHB1ENR_GPIOHEN_Pos  (7U)
#define RCC_AHB1ENR_DMA1EN_Pos   (21U)
#define RCC_AHB1ENR_DMA2EN_Pos   (22U)
#define RCC_APB1ENR_SPI2EN_Pos   (14U)
#define RCC_APB1ENR_SPI3EN_Pos   (15U)
#define RCC_APB1ENR_USART2EN_Pos (17U)
#define RCC_APB1ENR_I2C1EN_Pos   (21U)
#define RCC_APB1ENR_I2C2EN_Pos   (22U)
#define RCC_APB1ENR_I2C3EN_Pos   (23U)
#define RCC_APB2ENR_USART1EN_Pos (4U)
#define RCC_APB2ENR_USART6EN_Pos (5U)
#define RCC_APB2ENR_SPI1EN_Pos   (12U)
#define RCC_APB2ENR_SPI4EN_Pos   (13U)
#define RCC_APB2ENR_SYSCFGEN_Pos (14U)
#define RCC_APB2ENR_SPI5EN_Pos   (20U)

/* DMA stream CR/FCR and LISR/HISR/LIFCR/HIFCR bits (RM0383 §9.5) */
#define DMA_SxCR_EN_Pos     (0U)
#define DMA_SxCR_EN_Msk     (0x1UL << DMA_SxCR_EN_Pos)
#define DMA_SxCR_EN         DMA_SxCR_EN_Msk
#define DMA_SxCR_DMEIE_Pos  (1U)
#define DMA_SxCR_DMEIE_Msk  (0x1UL << DMA_SxCR_DMEIE_Pos)
#define DMA_SxCR_TEIE_Pos   (2U)
#define DMA_SxCR_TEIE_Msk   (0x1UL << DMA_SxCR_TEIE_Pos)
#define DMA_SxCR_HTIE_Pos   (3U)
#define DMA_SxCR_HTIE_Msk   (0x1UL << DMA_SxCR_HTIE_Pos)
#define DMA_SxCR_TCIE_Pos   (4U)
#define DMA_SxCR_TCIE_Msk   (0x1UL << DMA_SxCR_TCIE_Pos)
#define DMA_SxCR_PFCTRL_Pos (5U)
#define DMA_SxCR_PFCTRL_Msk (0x1UL << DMA_SxCR_PFCTRL_Pos)
#define DMA_SxCR_DIR_Pos    (6U)
#define DMA_SxCR_DIR_Msk    (0x3UL << DMA_SxCR_DIR_Pos)
#define DMA_SxCR_CIRC_Pos   (8U)
#define DMA_SxCR_CIRC_Msk   (0x1UL << DMA_SxCR_CIRC_Pos)
#define DMA_SxCR_PINC_Pos   (9U)
#define DMA_SxCR_PINC_Msk   (0x1UL << DMA_SxCR_PINC_Pos)
#define DMA_SxCR_MINC_Pos   (10U)
#define DMA_SxCR_MINC_Msk   (0x1UL << DMA_SxCR_MINC_Pos)
#define DMA_SxCR_PSIZE_Pos  (11U)
#define DMA_SxCR_PSIZE_Msk  (0x3UL << DMA_SxCR_PSIZE_Pos)
#define DMA_SxCR_MSIZE_Pos  (13U)
#define DMA_SxCR_MSIZE_Msk  (0x3UL << DMA_SxCR_MSIZE_Pos)
#define DMA_SxCR_PINCOS_Pos (15U)
#define DMA_SxCR_PINCOS_Msk (0x1UL << DMA_SxCR_PINCOS_Pos)
#define DMA_SxCR_PL_Pos     (16U)
#define DMA_SxCR_PL_Msk     (0x3UL << DMA_SxCR_PL_Pos)
#define DMA_SxCR_DBM_Pos    (18U)
#define DMA_SxCR_DBM_Msk    (0x1UL << DMA_SxCR_DBM_Pos)
#define DMA_SxCR_CT_Pos     (19U)
#define DMA_SxCR_CT_Msk     (0x1UL << DMA_SxCR_CT_Pos)
#define DMA_SxCR_ACK_Pos    (20U)
#define DMA_SxCR_ACK_Msk    (0x1UL << DMA_SxCR_ACK_Pos)
#define DMA_SxCR_PBURST_Pos (21U)
#define DMA_SxCR_PBURST_Msk (0x3UL << DMA_SxCR_PBURST_Pos)
#define DMA_SxCR_MBURST_Pos (23U)
#define DMA_SxCR_MBURST_Msk (0x3UL << DMA_SxCR_MBURST_Pos)
#define DMA_SxCR_CHSEL_Pos  (25U)
#define DMA_SxCR_CHSEL_Msk  (0x7UL << DMA_SxCR_CHSEL_Pos)

#define DMA_SxFCR_FTH_Pos   (0U)
#define DMA_SxFCR_FTH_Msk   (0x3UL << DMA_SxFCR_FTH_Pos)
#define DMA_SxFCR_DMDIS_Pos (2U)
#define DMA_SxFCR_DMDIS_Msk (0x1UL << DMA_SxFCR_DMDIS_Pos)
#define DMA_SxFCR_FS_Pos    (3U)
#define DMA_SxFCR_FS_Msk    (0x7UL << DMA_SxFCR_FS_Pos)
#define DMA_SxFCR_FEIE_Pos  (7U)
#define DMA_SxFCR_FEIE_Msk  (0x1UL << DMA_SxFCR_FEIE_Pos)

#define DMA_LISR_FEIF0_Pos  (0U)
#define DMA_LISR_DMEIF0_Pos (2U)
#define DMA_LISR_TEIF0_Pos  (3U)
#define DMA_LISR_HTIF0_Pos  (4U)
#define DMA_LISR_TCIF0_Pos  (5U)
#define DMA_LISR_FEIF1_Pos  (6U)
#define DMA_LISR_DMEIF1_Pos (8U)
#define DMA_LISR_TEIF1_Pos  (9U)
#define DMA_LISR_HTIF1_Pos  (10U)
#define DMA_LISR_TCIF1_Pos  (11U)
#define DMA_LISR_FEIF2_Pos  (16U)
#define DMA_LISR_DMEIF2_Pos (18U)
#define DMA_LISR_TEIF2_Pos  (19U)
#define DMA_LISR_HTIF2_Pos  (20U)
#define DMA_LISR_TCIF2_Pos  (21U)
#define DMA_LISR_FEIF3_Pos  (22U)
#define DMA_LISR_DMEIF3_Pos (24U)
#define DMA_LISR_TEIF3_Pos  (25U)
#define DMA_LISR_HTIF3_Pos  (26U)
#define DMA_LISR_TCIF3_Pos  (27U)

#define DMA_HISR_FEIF4_Pos  (0U)
#define DMA_HISR_DMEIF4_Pos (2U)
#define DMA_HISR_TEIF4_Pos  (3U)
#define DMA_HISR_HTIF4_Pos  (4U)
#define DMA_HISR_TCIF4_Pos  (5U)
#define DMA_HISR_FEIF5_Pos  (6U)
#define DMA_HISR_DMEIF5_Pos (8U)
#define DMA_HISR_TEIF5_Pos  (9U)
#define DMA_HISR_HTIF5_Pos  (10U)
#define DMA_HISR_TCIF5_Pos  (11U)
#define DMA_HISR_FEIF6_Pos  (16U)
#define DMA_HISR_DMEIF6_Pos (18U)
#define DMA_HISR_TEIF6_Pos  (19U)
#define DMA_HISR_HTIF6_Pos  (20U)
#define DMA_HISR_TCIF6_Pos  (21U)
#define DMA_HISR_FEIF7_Pos  (22U)
#define DMA_HISR_DMEIF7_Pos (24U)
#define DMA_HISR_TEIF7_Pos  (25U)
#define DMA_HISR_HTIF7_Pos  (26U)
#define DMA_HISR_TCIF7_Pos  (27U)

/* USART v1 bit definitions (RM0383 §19.6; F4 includes OVER8) */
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
#define USART_CR1_OVER8_Pos  (15U)
#define USART_CR1_OVER8_Msk  (0x1UL << USART_CR1_OVER8_Pos)
#define USART_CR1_OVER8      USART_CR1_OVER8_Msk

#define USART_CR2_STOP_Pos (12U)
#define USART_CR2_STOP_Msk (0x3UL << USART_CR2_STOP_Pos)

#define USART_CR3_EIE_Pos    (0U)
#define USART_CR3_EIE_Msk    (0x1UL << USART_CR3_EIE_Pos)
#define USART_CR3_EIE        USART_CR3_EIE_Msk
#define USART_CR3_DMAR_Pos   (6U)
#define USART_CR3_DMAR_Msk   (0x1UL << USART_CR3_DMAR_Pos)
#define USART_CR3_DMAR       USART_CR3_DMAR_Msk
#define USART_CR3_DMAT_Pos   (7U)
#define USART_CR3_DMAT_Msk   (0x1UL << USART_CR3_DMAT_Pos)
#define USART_CR3_DMAT       USART_CR3_DMAT_Msk
#define USART_CR3_RTSE_Pos   (8U)
#define USART_CR3_RTSE_Msk   (0x1UL << USART_CR3_RTSE_Pos)
#define USART_CR3_CTSE_Pos   (9U)
#define USART_CR3_CTSE_Msk   (0x1UL << USART_CR3_CTSE_Pos)
#define USART_CR3_CTSIE_Pos  (10U)
#define USART_CR3_CTSIE_Msk  (0x1UL << USART_CR3_CTSIE_Pos)
#define USART_CR3_ONEBIT_Pos (11U)
#define USART_CR3_ONEBIT_Msk (0x1UL << USART_CR3_ONEBIT_Pos)

#ifdef __cplusplus
}
#endif

#endif /* MDRV_SHADOW_STM32F411XE_H */
