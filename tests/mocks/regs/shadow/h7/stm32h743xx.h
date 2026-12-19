#ifndef MDRV_SHADOW_STM32H743XX_H
#define MDRV_SHADOW_STM32H743XX_H

/* Shadow CMSIS device header for host register-shim tests (STM32H743xx).
 * Layouts, bit positions, and IRQn values mirror third_party/cmsis_device_h7/Include/stm32h743xx.h.
 * Peripheral *_BASE macros resolve to host RAM inside g_mdrv_shadow_h7.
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
    USART3_IRQn = 39,
    DMA1_Stream7_IRQn = 47,
    UART4_IRQn = 52,
    UART5_IRQn = 53,
    DMA2_Stream0_IRQn = 56,
    DMA2_Stream1_IRQn = 57,
    DMA2_Stream2_IRQn = 58,
    DMA2_Stream3_IRQn = 59,
    DMA2_Stream4_IRQn = 60,
    DMA2_Stream5_IRQn = 68,
    DMA2_Stream6_IRQn = 69,
    DMA2_Stream7_IRQn = 70,
    USART6_IRQn = 71,
    UART7_IRQn = 82,
    UART8_IRQn = 83,
    DMAMUX1_OVR_IRQn = 102
} IRQn_Type;

typedef struct {
    __IO uint32_t CR;
    __IO uint32_t HSICFGR;
    __IO uint32_t CRRCR;
    __IO uint32_t CSICFGR;
    __IO uint32_t CFGR;
    uint32_t RESERVED1;
    __IO uint32_t D1CFGR;
    __IO uint32_t D2CFGR;
    __IO uint32_t D3CFGR;
    uint32_t RESERVED2;
    __IO uint32_t PLLCKSELR;
    __IO uint32_t PLLCFGR;
    __IO uint32_t PLL1DIVR;
    __IO uint32_t PLL1FRACR;
    __IO uint32_t PLL2DIVR;
    __IO uint32_t PLL2FRACR;
    __IO uint32_t PLL3DIVR;
    __IO uint32_t PLL3FRACR;
    uint32_t RESERVED3;
    __IO uint32_t D1CCIPR;
    __IO uint32_t D2CCIP1R;
    __IO uint32_t D2CCIP2R;
    __IO uint32_t D3CCIPR;
    uint32_t RESERVED4;
    __IO uint32_t CIER;
    __IO uint32_t CIFR;
    __IO uint32_t CICR;
    uint32_t RESERVED5;
    __IO uint32_t BDCR;
    __IO uint32_t CSR;
    uint32_t RESERVED6;
    __IO uint32_t AHB3RSTR;
    __IO uint32_t AHB1RSTR;
    __IO uint32_t AHB2RSTR;
    __IO uint32_t AHB4RSTR;
    __IO uint32_t APB3RSTR;
    __IO uint32_t APB1LRSTR;
    __IO uint32_t APB1HRSTR;
    __IO uint32_t APB2RSTR;
    __IO uint32_t APB4RSTR;
    __IO uint32_t GCR;
    uint32_t RESERVED8;
    __IO uint32_t D3AMR;
    uint32_t RESERVED11[9];
    __IO uint32_t RSR;
    __IO uint32_t AHB3ENR;
    __IO uint32_t AHB1ENR;
    __IO uint32_t AHB2ENR;
    __IO uint32_t AHB4ENR;
    __IO uint32_t APB3ENR;
    __IO uint32_t APB1LENR;
    __IO uint32_t APB1HENR;
    __IO uint32_t APB2ENR;
    __IO uint32_t APB4ENR;
    uint32_t RESERVED12;
    __IO uint32_t AHB3LPENR;
    __IO uint32_t AHB1LPENR;
    __IO uint32_t AHB2LPENR;
    __IO uint32_t AHB4LPENR;
    __IO uint32_t APB3LPENR;
    __IO uint32_t APB1LLPENR;
    __IO uint32_t APB1HLPENR;
    __IO uint32_t APB2LPENR;
    __IO uint32_t APB4LPENR;
    uint32_t RESERVED13[4];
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
    __IO uint32_t CCR;
} DMAMUX_Channel_TypeDef;

typedef struct {
    __IO uint32_t CSR;
    __IO uint32_t CFR;
} DMAMUX_ChannelStatus_TypeDef;

typedef struct {
    __IO uint32_t CR1;
    __IO uint32_t CR2;
    __IO uint32_t CR3;
    __IO uint32_t BRR;
    __IO uint32_t GTPR;
    __IO uint32_t RTOR;
    __IO uint32_t RQR;
    __IO uint32_t ISR;
    __IO uint32_t ICR;
    __IO uint32_t RDR;
    __IO uint32_t TDR;
    __IO uint32_t PRESC;
} USART_TypeDef;

/* RM0433: DMA2 is 0x400 bytes after DMA1, DMAMUX1 is 0x800 bytes after DMA1,
 * streams start at controller base + 0x10 with a 0x18-byte stride, and
 * DMAMUX1_ChannelStatus sits at DMAMUX1_BASE + 0x80. */
typedef struct {
    DMA_TypeDef ctrl;
    DMA_Stream_TypeDef stream[8];
    uint8_t reserved[0x400U - sizeof(DMA_TypeDef) - (8U * sizeof(DMA_Stream_TypeDef))];
} mdrv_shadow_h7_dma_block_t;

typedef struct {
    RCC_TypeDef rcc;
    mdrv_shadow_h7_dma_block_t dma_block[2];
    DMAMUX_Channel_TypeDef dmamux1_ch[16];
    uint32_t dmamux1_reserved[16]; /* pads ChannelStatus to DMAMUX1_BASE + 0x80 */
    DMAMUX_ChannelStatus_TypeDef dmamux1_status;
    /* [0]=USART1, [1]=USART2, [2]=USART3, [3]=UART4, [4]=UART5, [5]=USART6, [6]=UART7, [7]=UART8 */
    USART_TypeDef usart[8];
} mdrv_shadow_h7_bank_t;

extern mdrv_shadow_h7_bank_t g_mdrv_shadow_h7;

#define RCC_BASE                   ((uintptr_t)(&g_mdrv_shadow_h7.rcc))
#define DMA1_BASE                  ((uintptr_t)(&g_mdrv_shadow_h7.dma_block[0].ctrl))
#define DMA2_BASE                  ((uintptr_t)(&g_mdrv_shadow_h7.dma_block[1].ctrl))
#define DMA1_Stream0_BASE          ((uintptr_t)(&g_mdrv_shadow_h7.dma_block[0].stream[0]))
#define DMA1_Stream1_BASE          ((uintptr_t)(&g_mdrv_shadow_h7.dma_block[0].stream[1]))
#define DMA1_Stream2_BASE          ((uintptr_t)(&g_mdrv_shadow_h7.dma_block[0].stream[2]))
#define DMA1_Stream3_BASE          ((uintptr_t)(&g_mdrv_shadow_h7.dma_block[0].stream[3]))
#define DMA1_Stream4_BASE          ((uintptr_t)(&g_mdrv_shadow_h7.dma_block[0].stream[4]))
#define DMA1_Stream5_BASE          ((uintptr_t)(&g_mdrv_shadow_h7.dma_block[0].stream[5]))
#define DMA1_Stream6_BASE          ((uintptr_t)(&g_mdrv_shadow_h7.dma_block[0].stream[6]))
#define DMA1_Stream7_BASE          ((uintptr_t)(&g_mdrv_shadow_h7.dma_block[0].stream[7]))
#define DMA2_Stream0_BASE          ((uintptr_t)(&g_mdrv_shadow_h7.dma_block[1].stream[0]))
#define DMA2_Stream1_BASE          ((uintptr_t)(&g_mdrv_shadow_h7.dma_block[1].stream[1]))
#define DMA2_Stream2_BASE          ((uintptr_t)(&g_mdrv_shadow_h7.dma_block[1].stream[2]))
#define DMA2_Stream3_BASE          ((uintptr_t)(&g_mdrv_shadow_h7.dma_block[1].stream[3]))
#define DMA2_Stream4_BASE          ((uintptr_t)(&g_mdrv_shadow_h7.dma_block[1].stream[4]))
#define DMA2_Stream5_BASE          ((uintptr_t)(&g_mdrv_shadow_h7.dma_block[1].stream[5]))
#define DMA2_Stream6_BASE          ((uintptr_t)(&g_mdrv_shadow_h7.dma_block[1].stream[6]))
#define DMA2_Stream7_BASE          ((uintptr_t)(&g_mdrv_shadow_h7.dma_block[1].stream[7]))
#define DMAMUX1_BASE               ((uintptr_t)(&g_mdrv_shadow_h7.dmamux1_ch[0]))
#define DMAMUX1_Channel0_BASE      ((uintptr_t)(&g_mdrv_shadow_h7.dmamux1_ch[0]))
#define DMAMUX1_Channel1_BASE      ((uintptr_t)(&g_mdrv_shadow_h7.dmamux1_ch[1]))
#define DMAMUX1_Channel2_BASE      ((uintptr_t)(&g_mdrv_shadow_h7.dmamux1_ch[2]))
#define DMAMUX1_Channel3_BASE      ((uintptr_t)(&g_mdrv_shadow_h7.dmamux1_ch[3]))
#define DMAMUX1_Channel4_BASE      ((uintptr_t)(&g_mdrv_shadow_h7.dmamux1_ch[4]))
#define DMAMUX1_Channel5_BASE      ((uintptr_t)(&g_mdrv_shadow_h7.dmamux1_ch[5]))
#define DMAMUX1_Channel6_BASE      ((uintptr_t)(&g_mdrv_shadow_h7.dmamux1_ch[6]))
#define DMAMUX1_Channel7_BASE      ((uintptr_t)(&g_mdrv_shadow_h7.dmamux1_ch[7]))
#define DMAMUX1_Channel8_BASE      ((uintptr_t)(&g_mdrv_shadow_h7.dmamux1_ch[8]))
#define DMAMUX1_Channel9_BASE      ((uintptr_t)(&g_mdrv_shadow_h7.dmamux1_ch[9]))
#define DMAMUX1_Channel10_BASE     ((uintptr_t)(&g_mdrv_shadow_h7.dmamux1_ch[10]))
#define DMAMUX1_Channel11_BASE     ((uintptr_t)(&g_mdrv_shadow_h7.dmamux1_ch[11]))
#define DMAMUX1_Channel12_BASE     ((uintptr_t)(&g_mdrv_shadow_h7.dmamux1_ch[12]))
#define DMAMUX1_Channel13_BASE     ((uintptr_t)(&g_mdrv_shadow_h7.dmamux1_ch[13]))
#define DMAMUX1_Channel14_BASE     ((uintptr_t)(&g_mdrv_shadow_h7.dmamux1_ch[14]))
#define DMAMUX1_Channel15_BASE     ((uintptr_t)(&g_mdrv_shadow_h7.dmamux1_ch[15]))
#define DMAMUX1_ChannelStatus_BASE ((uintptr_t)(&g_mdrv_shadow_h7.dmamux1_status))
#define USART1_BASE                ((uintptr_t)(&g_mdrv_shadow_h7.usart[0]))
#define USART2_BASE                ((uintptr_t)(&g_mdrv_shadow_h7.usart[1]))
#define USART3_BASE                ((uintptr_t)(&g_mdrv_shadow_h7.usart[2]))
#define UART4_BASE                 ((uintptr_t)(&g_mdrv_shadow_h7.usart[3]))
#define UART5_BASE                 ((uintptr_t)(&g_mdrv_shadow_h7.usart[4]))
#define USART6_BASE                ((uintptr_t)(&g_mdrv_shadow_h7.usart[5]))
#define UART7_BASE                 ((uintptr_t)(&g_mdrv_shadow_h7.usart[6]))
#define UART8_BASE                 ((uintptr_t)(&g_mdrv_shadow_h7.usart[7]))

#define RCC                   (&g_mdrv_shadow_h7.rcc)
#define DMA1                  (&g_mdrv_shadow_h7.dma_block[0].ctrl)
#define DMA2                  (&g_mdrv_shadow_h7.dma_block[1].ctrl)
#define DMA1_Stream0          (&g_mdrv_shadow_h7.dma_block[0].stream[0])
#define DMA1_Stream1          (&g_mdrv_shadow_h7.dma_block[0].stream[1])
#define DMA1_Stream2          (&g_mdrv_shadow_h7.dma_block[0].stream[2])
#define DMA1_Stream3          (&g_mdrv_shadow_h7.dma_block[0].stream[3])
#define DMA1_Stream4          (&g_mdrv_shadow_h7.dma_block[0].stream[4])
#define DMA1_Stream5          (&g_mdrv_shadow_h7.dma_block[0].stream[5])
#define DMA1_Stream6          (&g_mdrv_shadow_h7.dma_block[0].stream[6])
#define DMA1_Stream7          (&g_mdrv_shadow_h7.dma_block[0].stream[7])
#define DMA2_Stream0          (&g_mdrv_shadow_h7.dma_block[1].stream[0])
#define DMA2_Stream1          (&g_mdrv_shadow_h7.dma_block[1].stream[1])
#define DMA2_Stream2          (&g_mdrv_shadow_h7.dma_block[1].stream[2])
#define DMA2_Stream3          (&g_mdrv_shadow_h7.dma_block[1].stream[3])
#define DMA2_Stream4          (&g_mdrv_shadow_h7.dma_block[1].stream[4])
#define DMA2_Stream5          (&g_mdrv_shadow_h7.dma_block[1].stream[5])
#define DMA2_Stream6          (&g_mdrv_shadow_h7.dma_block[1].stream[6])
#define DMA2_Stream7          (&g_mdrv_shadow_h7.dma_block[1].stream[7])
#define DMAMUX1_Channel0      (&g_mdrv_shadow_h7.dmamux1_ch[0])
#define DMAMUX1_Channel1      (&g_mdrv_shadow_h7.dmamux1_ch[1])
#define DMAMUX1_Channel2      (&g_mdrv_shadow_h7.dmamux1_ch[2])
#define DMAMUX1_Channel3      (&g_mdrv_shadow_h7.dmamux1_ch[3])
#define DMAMUX1_Channel4      (&g_mdrv_shadow_h7.dmamux1_ch[4])
#define DMAMUX1_Channel5      (&g_mdrv_shadow_h7.dmamux1_ch[5])
#define DMAMUX1_Channel6      (&g_mdrv_shadow_h7.dmamux1_ch[6])
#define DMAMUX1_Channel7      (&g_mdrv_shadow_h7.dmamux1_ch[7])
#define DMAMUX1_Channel8      (&g_mdrv_shadow_h7.dmamux1_ch[8])
#define DMAMUX1_Channel9      (&g_mdrv_shadow_h7.dmamux1_ch[9])
#define DMAMUX1_Channel10     (&g_mdrv_shadow_h7.dmamux1_ch[10])
#define DMAMUX1_Channel11     (&g_mdrv_shadow_h7.dmamux1_ch[11])
#define DMAMUX1_Channel12     (&g_mdrv_shadow_h7.dmamux1_ch[12])
#define DMAMUX1_Channel13     (&g_mdrv_shadow_h7.dmamux1_ch[13])
#define DMAMUX1_Channel14     (&g_mdrv_shadow_h7.dmamux1_ch[14])
#define DMAMUX1_Channel15     (&g_mdrv_shadow_h7.dmamux1_ch[15])
#define DMAMUX1_ChannelStatus (&g_mdrv_shadow_h7.dmamux1_status)
#define USART1                (&g_mdrv_shadow_h7.usart[0])
#define USART2                (&g_mdrv_shadow_h7.usart[1])
#define USART3                (&g_mdrv_shadow_h7.usart[2])
#define UART4                 (&g_mdrv_shadow_h7.usart[3])
#define UART5                 (&g_mdrv_shadow_h7.usart[4])
#define USART6                (&g_mdrv_shadow_h7.usart[5])
#define UART7                 (&g_mdrv_shadow_h7.usart[6])
#define UART8                 (&g_mdrv_shadow_h7.usart[7])

/* RCC bit positions (RM0433 §8.7.29-§8.7.48) */
#define RCC_AHB1RSTR_DMA1RST_Pos    (0U)
#define RCC_AHB1RSTR_DMA2RST_Pos    (1U)
#define RCC_AHB4RSTR_GPIOARST_Pos   (0U)
#define RCC_AHB4RSTR_GPIOBRST_Pos   (1U)
#define RCC_AHB4RSTR_GPIOCRST_Pos   (2U)
#define RCC_AHB4RSTR_GPIODRST_Pos   (3U)
#define RCC_AHB4RSTR_GPIOERST_Pos   (4U)
#define RCC_AHB4RSTR_GPIOFRST_Pos   (5U)
#define RCC_AHB4RSTR_GPIOGRST_Pos   (6U)
#define RCC_AHB4RSTR_GPIOHRST_Pos   (7U)
#define RCC_AHB4RSTR_GPIOIRST_Pos   (8U)
#define RCC_AHB4RSTR_GPIOJRST_Pos   (9U)
#define RCC_AHB4RSTR_GPIOKRST_Pos   (10U)
#define RCC_AHB4RSTR_BDMARST_Pos    (21U)
#define RCC_APB1LRSTR_SPI2RST_Pos   (14U)
#define RCC_APB1LRSTR_SPI3RST_Pos   (15U)
#define RCC_APB1LRSTR_USART2RST_Pos (17U)
#define RCC_APB1LRSTR_USART3RST_Pos (18U)
#define RCC_APB1LRSTR_UART4RST_Pos  (19U)
#define RCC_APB1LRSTR_UART5RST_Pos  (20U)
#define RCC_APB1LRSTR_I2C1RST_Pos   (21U)
#define RCC_APB1LRSTR_I2C2RST_Pos   (22U)
#define RCC_APB1LRSTR_I2C3RST_Pos   (23U)
#define RCC_APB1LRSTR_UART7RST_Pos  (30U)
#define RCC_APB1LRSTR_UART8RST_Pos  (31U)
#define RCC_APB1HRSTR_FDCANRST_Pos  (8U)
#define RCC_APB2RSTR_USART1RST_Pos  (4U)
#define RCC_APB2RSTR_USART6RST_Pos  (5U)
#define RCC_APB2RSTR_SPI1RST_Pos    (12U)
#define RCC_APB2RSTR_SPI4RST_Pos    (13U)
#define RCC_APB2RSTR_SPI5RST_Pos    (20U)
#define RCC_APB4RSTR_SYSCFGRST_Pos  (1U)
#define RCC_APB4RSTR_SPI6RST_Pos    (5U)
#define RCC_APB4RSTR_I2C4RST_Pos    (7U)

#define RCC_AHB1ENR_DMA1EN_Pos    (0U)
#define RCC_AHB1ENR_DMA2EN_Pos    (1U)
#define RCC_AHB4ENR_GPIOAEN_Pos   (0U)
#define RCC_AHB4ENR_GPIOBEN_Pos   (1U)
#define RCC_AHB4ENR_GPIOCEN_Pos   (2U)
#define RCC_AHB4ENR_GPIODEN_Pos   (3U)
#define RCC_AHB4ENR_GPIOEEN_Pos   (4U)
#define RCC_AHB4ENR_GPIOFEN_Pos   (5U)
#define RCC_AHB4ENR_GPIOGEN_Pos   (6U)
#define RCC_AHB4ENR_GPIOHEN_Pos   (7U)
#define RCC_AHB4ENR_GPIOIEN_Pos   (8U)
#define RCC_AHB4ENR_GPIOJEN_Pos   (9U)
#define RCC_AHB4ENR_GPIOKEN_Pos   (10U)
#define RCC_AHB4ENR_BDMAEN_Pos    (21U)
#define RCC_APB1LENR_SPI2EN_Pos   (14U)
#define RCC_APB1LENR_SPI3EN_Pos   (15U)
#define RCC_APB1LENR_USART2EN_Pos (17U)
#define RCC_APB1LENR_USART3EN_Pos (18U)
#define RCC_APB1LENR_UART4EN_Pos  (19U)
#define RCC_APB1LENR_UART5EN_Pos  (20U)
#define RCC_APB1LENR_I2C1EN_Pos   (21U)
#define RCC_APB1LENR_I2C2EN_Pos   (22U)
#define RCC_APB1LENR_I2C3EN_Pos   (23U)
#define RCC_APB1LENR_UART7EN_Pos  (30U)
#define RCC_APB1LENR_UART8EN_Pos  (31U)
#define RCC_APB1HENR_FDCANEN_Pos  (8U)
#define RCC_APB2ENR_USART1EN_Pos  (4U)
#define RCC_APB2ENR_USART6EN_Pos  (5U)
#define RCC_APB2ENR_SPI1EN_Pos    (12U)
#define RCC_APB2ENR_SPI4EN_Pos    (13U)
#define RCC_APB2ENR_SPI5EN_Pos    (20U)
#define RCC_APB4ENR_SYSCFGEN_Pos  (1U)
#define RCC_APB4ENR_SPI6EN_Pos    (5U)
#define RCC_APB4ENR_I2C4EN_Pos    (7U)

/* DMA stream CR/FCR bits (RM0433 §15.5) */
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
#define DMA_SxCR_TRBUFF_Pos (20U)
#define DMA_SxCR_TRBUFF_Msk (0x1UL << DMA_SxCR_TRBUFF_Pos)
#define DMA_SxCR_PBURST_Pos (21U)
#define DMA_SxCR_PBURST_Msk (0x3UL << DMA_SxCR_PBURST_Pos)
#define DMA_SxCR_MBURST_Pos (23U)
#define DMA_SxCR_MBURST_Msk (0x3UL << DMA_SxCR_MBURST_Pos)

#define DMA_SxFCR_FTH_Pos   (0U)
#define DMA_SxFCR_FTH_Msk   (0x3UL << DMA_SxFCR_FTH_Pos)
#define DMA_SxFCR_DMDIS_Pos (2U)
#define DMA_SxFCR_DMDIS_Msk (0x1UL << DMA_SxFCR_DMDIS_Pos)
#define DMA_SxFCR_FS_Pos    (3U)
#define DMA_SxFCR_FS_Msk    (0x7UL << DMA_SxFCR_FS_Pos)
#define DMA_SxFCR_FEIE_Pos  (7U)
#define DMA_SxFCR_FEIE_Msk  (0x1UL << DMA_SxFCR_FEIE_Pos)

/* DMAMUX1 bits (RM0433 §17.6; DMAREQ_ID is 8 bits wide in stm32h743xx.h) */
#define DMAMUX_CxCR_DMAREQ_ID_Pos (0U)
#define DMAMUX_CxCR_DMAREQ_ID_Msk (0xFFUL << DMAMUX_CxCR_DMAREQ_ID_Pos)
#define DMAMUX_CxCR_SOIE_Pos      (8U)
#define DMAMUX_CxCR_SOIE_Msk      (0x1UL << DMAMUX_CxCR_SOIE_Pos)
#define DMAMUX_CxCR_EGE_Pos       (9U)
#define DMAMUX_CxCR_EGE_Msk       (0x1UL << DMAMUX_CxCR_EGE_Pos)
#define DMAMUX_CxCR_SE_Pos        (16U)
#define DMAMUX_CxCR_SE_Msk        (0x1UL << DMAMUX_CxCR_SE_Pos)
#define DMAMUX_CxCR_SPOL_Pos      (17U)
#define DMAMUX_CxCR_SPOL_Msk      (0x3UL << DMAMUX_CxCR_SPOL_Pos)
#define DMAMUX_CxCR_NBREQ_Pos     (19U)
#define DMAMUX_CxCR_NBREQ_Msk     (0x1FUL << DMAMUX_CxCR_NBREQ_Pos)

/* USART v2 bit definitions (RM0433 §48.8) */
#define USART_CR1_UE_Pos             (0U)
#define USART_CR1_UE_Msk             (0x1UL << USART_CR1_UE_Pos)
#define USART_CR1_UE                 USART_CR1_UE_Msk
#define USART_CR1_UESM_Pos           (1U)
#define USART_CR1_RE_Pos             (2U)
#define USART_CR1_RE_Msk             (0x1UL << USART_CR1_RE_Pos)
#define USART_CR1_RE                 USART_CR1_RE_Msk
#define USART_CR1_TE_Pos             (3U)
#define USART_CR1_TE_Msk             (0x1UL << USART_CR1_TE_Pos)
#define USART_CR1_TE                 USART_CR1_TE_Msk
#define USART_CR1_IDLEIE_Pos         (4U)
#define USART_CR1_IDLEIE_Msk         (0x1UL << USART_CR1_IDLEIE_Pos)
#define USART_CR1_RXNEIE_RXFNEIE_Pos (5U)
#define USART_CR1_RXNEIE_RXFNEIE_Msk (0x1UL << USART_CR1_RXNEIE_RXFNEIE_Pos)
#define USART_CR1_RXNEIE_RXFNEIE     USART_CR1_RXNEIE_RXFNEIE_Msk
#define USART_CR1_RXNEIE             USART_CR1_RXNEIE_RXFNEIE
#define USART_CR1_TCIE_Pos           (6U)
#define USART_CR1_TCIE_Msk           (0x1UL << USART_CR1_TCIE_Pos)
#define USART_CR1_TXEIE_TXFNFIE_Pos  (7U)
#define USART_CR1_TXEIE_TXFNFIE_Msk  (0x1UL << USART_CR1_TXEIE_TXFNFIE_Pos)
#define USART_CR1_TXEIE_TXFNFIE      USART_CR1_TXEIE_TXFNFIE_Msk
#define USART_CR1_TXEIE              USART_CR1_TXEIE_TXFNFIE
#define USART_CR1_PEIE_Pos           (8U)
#define USART_CR1_PEIE_Msk           (0x1UL << USART_CR1_PEIE_Pos)
#define USART_CR1_PS_Pos             (9U)
#define USART_CR1_PS_Msk             (0x1UL << USART_CR1_PS_Pos)
#define USART_CR1_PCE_Pos            (10U)
#define USART_CR1_PCE_Msk            (0x1UL << USART_CR1_PCE_Pos)
#define USART_CR1_WAKE_Pos           (11U)
#define USART_CR1_M0_Pos             (12U)
#define USART_CR1_M0_Msk             (0x1UL << USART_CR1_M0_Pos)
#define USART_CR1_M_Pos              (12U)
#define USART_CR1_M_Msk              (0x10001UL << USART_CR1_M_Pos)
#define USART_CR1_MME_Pos            (13U)
#define USART_CR1_CMIE_Pos           (14U)
#define USART_CR1_OVER8_Pos          (15U)
#define USART_CR1_OVER8_Msk          (0x1UL << USART_CR1_OVER8_Pos)
#define USART_CR1_OVER8              USART_CR1_OVER8_Msk
#define USART_CR1_M1_Pos             (28U)
#define USART_CR1_M1_Msk             (0x1UL << USART_CR1_M1_Pos)
#define USART_CR1_FIFOEN_Pos         (29U)
#define USART_CR1_FIFOEN_Msk         (0x1UL << USART_CR1_FIFOEN_Pos)
#define USART_CR1_FIFOEN             USART_CR1_FIFOEN_Msk

#define USART_CR2_STOP_Pos (12U)
#define USART_CR2_STOP_Msk (0x3UL << USART_CR2_STOP_Pos)

#define USART_CR3_EIE_Pos    (0U)
#define USART_CR3_EIE_Msk    (0x1UL << USART_CR3_EIE_Pos)
#define USART_CR3_DMAR_Pos   (6U)
#define USART_CR3_DMAR_Msk   (0x1UL << USART_CR3_DMAR_Pos)
#define USART_CR3_DMAT_Pos   (7U)
#define USART_CR3_DMAT_Msk   (0x1UL << USART_CR3_DMAT_Pos)
#define USART_CR3_RTSE_Pos   (8U)
#define USART_CR3_CTSE_Pos   (9U)
#define USART_CR3_CTSIE_Pos  (10U)
#define USART_CR3_ONEBIT_Pos (11U)
#define USART_CR3_OVRDIS_Pos (12U)
#define USART_CR3_OVRDIS_Msk (0x1UL << USART_CR3_OVRDIS_Pos)
#define USART_CR3_OVRDIS     USART_CR3_OVRDIS_Msk

#define USART_RQR_RXFRQ_Pos (3U)
#define USART_RQR_RXFRQ_Msk (0x1UL << USART_RQR_RXFRQ_Pos)
#define USART_RQR_TXFRQ_Pos (4U)
#define USART_RQR_TXFRQ_Msk (0x1UL << USART_RQR_TXFRQ_Pos)

#define USART_ISR_PE_Pos         (0U)
#define USART_ISR_PE_Msk         (0x1UL << USART_ISR_PE_Pos)
#define USART_ISR_PE             USART_ISR_PE_Msk
#define USART_ISR_FE_Pos         (1U)
#define USART_ISR_FE_Msk         (0x1UL << USART_ISR_FE_Pos)
#define USART_ISR_FE             USART_ISR_FE_Msk
#define USART_ISR_NE_Pos         (2U)
#define USART_ISR_NE_Msk         (0x1UL << USART_ISR_NE_Pos)
#define USART_ISR_NE             USART_ISR_NE_Msk
#define USART_ISR_ORE_Pos        (3U)
#define USART_ISR_ORE_Msk        (0x1UL << USART_ISR_ORE_Pos)
#define USART_ISR_ORE            USART_ISR_ORE_Msk
#define USART_ISR_IDLE_Pos       (4U)
#define USART_ISR_IDLE_Msk       (0x1UL << USART_ISR_IDLE_Pos)
#define USART_ISR_IDLE           USART_ISR_IDLE_Msk
#define USART_ISR_RXNE_RXFNE_Pos (5U)
#define USART_ISR_RXNE_RXFNE_Msk (0x1UL << USART_ISR_RXNE_RXFNE_Pos)
#define USART_ISR_RXNE_RXFNE     USART_ISR_RXNE_RXFNE_Msk
#define USART_ISR_TC_Pos         (6U)
#define USART_ISR_TC_Msk         (0x1UL << USART_ISR_TC_Pos)
#define USART_ISR_TC             USART_ISR_TC_Msk
#define USART_ISR_TXE_TXFNF_Pos  (7U)
#define USART_ISR_TXE_TXFNF_Msk  (0x1UL << USART_ISR_TXE_TXFNF_Pos)
#define USART_ISR_TXE_TXFNF      USART_ISR_TXE_TXFNF_Msk
#define USART_ISR_BUSY_Pos       (16U)
#define USART_ISR_BUSY_Msk       (0x1UL << USART_ISR_BUSY_Pos)
#define USART_ISR_TEACK_Pos      (21U)
#define USART_ISR_TEACK_Msk      (0x1UL << USART_ISR_TEACK_Pos)
#define USART_ISR_REACK_Pos      (22U)
#define USART_ISR_REACK_Msk      (0x1UL << USART_ISR_REACK_Pos)

#define USART_ICR_PECF_Pos   (0U)
#define USART_ICR_PECF_Msk   (0x1UL << USART_ICR_PECF_Pos)
#define USART_ICR_FECF_Pos   (1U)
#define USART_ICR_FECF_Msk   (0x1UL << USART_ICR_FECF_Pos)
#define USART_ICR_NECF_Pos   (2U)
#define USART_ICR_NECF_Msk   (0x1UL << USART_ICR_NECF_Pos)
#define USART_ICR_ORECF_Pos  (3U)
#define USART_ICR_ORECF_Msk  (0x1UL << USART_ICR_ORECF_Pos)
#define USART_ICR_IDLECF_Pos (4U)
#define USART_ICR_IDLECF_Msk (0x1UL << USART_ICR_IDLECF_Pos)
#define USART_ICR_TCCF_Pos   (6U)
#define USART_ICR_TCCF_Msk   (0x1UL << USART_ICR_TCCF_Pos)
#define USART_ICR_LBDCF_Pos  (8U)
#define USART_ICR_LBDCF_Msk  (0x1UL << USART_ICR_LBDCF_Pos)
#define USART_ICR_CTSCF_Pos  (9U)
#define USART_ICR_CTSCF_Msk  (0x1UL << USART_ICR_CTSCF_Pos)
#define USART_ICR_RTOCF_Pos  (11U)
#define USART_ICR_RTOCF_Msk  (0x1UL << USART_ICR_RTOCF_Pos)
#define USART_ICR_EOBCF_Pos  (12U)
#define USART_ICR_EOBCF_Msk  (0x1UL << USART_ICR_EOBCF_Pos)
#define USART_ICR_CMCF_Pos   (17U)
#define USART_ICR_CMCF_Msk   (0x1UL << USART_ICR_CMCF_Pos)
#define USART_ICR_WUCF_Pos   (20U)
#define USART_ICR_WUCF_Msk   (0x1UL << USART_ICR_WUCF_Pos)

#define USART_PRESC_PRESCALER_Pos (0U)
#define USART_PRESC_PRESCALER_Msk (0xFUL << USART_PRESC_PRESCALER_Pos)

/* Bit aliases and field values verified against vendored CMSIS (STM32H743). */
#define DMA_SxCR_MBURST DMA_SxCR_MBURST_Msk
#define DMA_SxCR_MBURST_0 (0x1UL << DMA_SxCR_MBURST_Pos)
#define DMA_SxCR_MBURST_1 (0x2UL << DMA_SxCR_MBURST_Pos)
#define DMA_SxCR_PBURST DMA_SxCR_PBURST_Msk
#define DMA_SxCR_PBURST_0 (0x1UL << DMA_SxCR_PBURST_Pos)
#define DMA_SxCR_PBURST_1 (0x2UL << DMA_SxCR_PBURST_Pos)
#define DMA_SxCR_TRBUFF DMA_SxCR_TRBUFF_Msk
#define DMA_SxCR_CT DMA_SxCR_CT_Msk
#define DMA_SxCR_DBM DMA_SxCR_DBM_Msk
#define DMA_SxCR_PL DMA_SxCR_PL_Msk
#define DMA_SxCR_PL_0 (0x1UL << DMA_SxCR_PL_Pos)
#define DMA_SxCR_PL_1 (0x2UL << DMA_SxCR_PL_Pos)
#define DMA_SxCR_PINCOS DMA_SxCR_PINCOS_Msk
#define DMA_SxCR_MSIZE DMA_SxCR_MSIZE_Msk
#define DMA_SxCR_MSIZE_0 (0x1UL << DMA_SxCR_MSIZE_Pos)
#define DMA_SxCR_MSIZE_1 (0x2UL << DMA_SxCR_MSIZE_Pos)
#define DMA_SxCR_PSIZE DMA_SxCR_PSIZE_Msk
#define DMA_SxCR_PSIZE_0 (0x1UL << DMA_SxCR_PSIZE_Pos)
#define DMA_SxCR_PSIZE_1 (0x2UL << DMA_SxCR_PSIZE_Pos)
#define DMA_SxCR_MINC DMA_SxCR_MINC_Msk
#define DMA_SxCR_PINC DMA_SxCR_PINC_Msk
#define DMA_SxCR_CIRC DMA_SxCR_CIRC_Msk
#define DMA_SxCR_DIR DMA_SxCR_DIR_Msk
#define DMA_SxCR_DIR_0 (0x1UL << DMA_SxCR_DIR_Pos)
#define DMA_SxCR_DIR_1 (0x2UL << DMA_SxCR_DIR_Pos)
#define DMA_SxCR_PFCTRL DMA_SxCR_PFCTRL_Msk
#define DMA_SxCR_TCIE DMA_SxCR_TCIE_Msk
#define DMA_SxCR_HTIE DMA_SxCR_HTIE_Msk
#define DMA_SxCR_TEIE DMA_SxCR_TEIE_Msk
#define DMA_SxCR_DMEIE DMA_SxCR_DMEIE_Msk
#define DMA_SxFCR_FEIE DMA_SxFCR_FEIE_Msk
#define DMA_SxFCR_FS DMA_SxFCR_FS_Msk
#define DMA_SxFCR_FS_0 (0x1UL << DMA_SxFCR_FS_Pos)
#define DMA_SxFCR_FS_1 (0x2UL << DMA_SxFCR_FS_Pos)
#define DMA_SxFCR_FS_2 (0x4UL << DMA_SxFCR_FS_Pos)
#define DMA_SxFCR_DMDIS DMA_SxFCR_DMDIS_Msk
#define DMA_SxFCR_FTH DMA_SxFCR_FTH_Msk
#define DMA_SxFCR_FTH_0 (0x1UL << DMA_SxFCR_FTH_Pos)
#define DMA_SxFCR_FTH_1 (0x2UL << DMA_SxFCR_FTH_Pos)
#define DMAMUX_CxCR_DMAREQ_ID DMAMUX_CxCR_DMAREQ_ID_Msk
#define DMAMUX_CxCR_DMAREQ_ID_0 (0x01UL << DMAMUX_CxCR_DMAREQ_ID_Pos)
#define DMAMUX_CxCR_DMAREQ_ID_1 (0x02UL << DMAMUX_CxCR_DMAREQ_ID_Pos)
#define DMAMUX_CxCR_DMAREQ_ID_2 (0x04UL << DMAMUX_CxCR_DMAREQ_ID_Pos)
#define DMAMUX_CxCR_DMAREQ_ID_3 (0x08UL << DMAMUX_CxCR_DMAREQ_ID_Pos)
#define DMAMUX_CxCR_DMAREQ_ID_4 (0x10UL << DMAMUX_CxCR_DMAREQ_ID_Pos)
#define DMAMUX_CxCR_DMAREQ_ID_5 (0x20UL << DMAMUX_CxCR_DMAREQ_ID_Pos)
#define DMAMUX_CxCR_DMAREQ_ID_6 (0x40UL << DMAMUX_CxCR_DMAREQ_ID_Pos)
#define DMAMUX_CxCR_DMAREQ_ID_7 (0x80UL << DMAMUX_CxCR_DMAREQ_ID_Pos)
#define DMAMUX_CxCR_SOIE DMAMUX_CxCR_SOIE_Msk
#define DMAMUX_CxCR_EGE DMAMUX_CxCR_EGE_Msk
#define DMAMUX_CxCR_SE DMAMUX_CxCR_SE_Msk
#define DMAMUX_CxCR_SPOL DMAMUX_CxCR_SPOL_Msk
#define DMAMUX_CxCR_SPOL_0 (0x1UL << DMAMUX_CxCR_SPOL_Pos)
#define DMAMUX_CxCR_SPOL_1 (0x2UL << DMAMUX_CxCR_SPOL_Pos)
#define DMAMUX_CxCR_NBREQ DMAMUX_CxCR_NBREQ_Msk
#define DMAMUX_CxCR_NBREQ_0 (0x01UL << DMAMUX_CxCR_NBREQ_Pos)
#define DMAMUX_CxCR_NBREQ_1 (0x02UL << DMAMUX_CxCR_NBREQ_Pos)
#define DMAMUX_CxCR_NBREQ_2 (0x04UL << DMAMUX_CxCR_NBREQ_Pos)
#define DMAMUX_CxCR_NBREQ_3 (0x08UL << DMAMUX_CxCR_NBREQ_Pos)
#define DMAMUX_CxCR_NBREQ_4 (0x10UL << DMAMUX_CxCR_NBREQ_Pos)
#define RCC_AHB1ENR_DMA1EN_Msk (0x1UL << RCC_AHB1ENR_DMA1EN_Pos)
#define RCC_AHB1ENR_DMA1EN RCC_AHB1ENR_DMA1EN_Msk
#define RCC_AHB1ENR_DMA2EN_Msk (0x1UL << RCC_AHB1ENR_DMA2EN_Pos)
#define RCC_AHB1ENR_DMA2EN RCC_AHB1ENR_DMA2EN_Msk
#define RCC_AHB4ENR_GPIOAEN_Msk (0x1UL << RCC_AHB4ENR_GPIOAEN_Pos)
#define RCC_AHB4ENR_GPIOAEN RCC_AHB4ENR_GPIOAEN_Msk
#define RCC_AHB4ENR_GPIOBEN_Msk (0x1UL << RCC_AHB4ENR_GPIOBEN_Pos)
#define RCC_AHB4ENR_GPIOBEN RCC_AHB4ENR_GPIOBEN_Msk
#define RCC_AHB4ENR_GPIOCEN_Msk (0x1UL << RCC_AHB4ENR_GPIOCEN_Pos)
#define RCC_AHB4ENR_GPIOCEN RCC_AHB4ENR_GPIOCEN_Msk
#define RCC_AHB4ENR_GPIODEN_Msk (0x1UL << RCC_AHB4ENR_GPIODEN_Pos)
#define RCC_AHB4ENR_GPIODEN RCC_AHB4ENR_GPIODEN_Msk
#define RCC_AHB4ENR_GPIOEEN_Msk (0x1UL << RCC_AHB4ENR_GPIOEEN_Pos)
#define RCC_AHB4ENR_GPIOEEN RCC_AHB4ENR_GPIOEEN_Msk
#define RCC_AHB4ENR_GPIOFEN_Msk (0x1UL << RCC_AHB4ENR_GPIOFEN_Pos)
#define RCC_AHB4ENR_GPIOFEN RCC_AHB4ENR_GPIOFEN_Msk
#define RCC_AHB4ENR_GPIOGEN_Msk (0x1UL << RCC_AHB4ENR_GPIOGEN_Pos)
#define RCC_AHB4ENR_GPIOGEN RCC_AHB4ENR_GPIOGEN_Msk
#define RCC_AHB4ENR_GPIOHEN_Msk (0x1UL << RCC_AHB4ENR_GPIOHEN_Pos)
#define RCC_AHB4ENR_GPIOHEN RCC_AHB4ENR_GPIOHEN_Msk
#define RCC_AHB4ENR_GPIOIEN_Msk (0x1UL << RCC_AHB4ENR_GPIOIEN_Pos)
#define RCC_AHB4ENR_GPIOIEN RCC_AHB4ENR_GPIOIEN_Msk
#define RCC_AHB4ENR_GPIOJEN_Msk (0x1UL << RCC_AHB4ENR_GPIOJEN_Pos)
#define RCC_AHB4ENR_GPIOJEN RCC_AHB4ENR_GPIOJEN_Msk
#define RCC_AHB4ENR_GPIOKEN_Msk (0x1UL << RCC_AHB4ENR_GPIOKEN_Pos)
#define RCC_AHB4ENR_GPIOKEN RCC_AHB4ENR_GPIOKEN_Msk
#define RCC_AHB4ENR_BDMAEN_Msk (0x1UL << RCC_AHB4ENR_BDMAEN_Pos)
#define RCC_AHB4ENR_BDMAEN RCC_AHB4ENR_BDMAEN_Msk
#define RCC_APB1LENR_SPI2EN_Msk (0x1UL << RCC_APB1LENR_SPI2EN_Pos)
#define RCC_APB1LENR_SPI2EN RCC_APB1LENR_SPI2EN_Msk
#define RCC_APB1LENR_SPI3EN_Msk (0x1UL << RCC_APB1LENR_SPI3EN_Pos)
#define RCC_APB1LENR_SPI3EN RCC_APB1LENR_SPI3EN_Msk
#define RCC_APB1LENR_USART2EN_Msk (0x1UL << RCC_APB1LENR_USART2EN_Pos)
#define RCC_APB1LENR_USART2EN RCC_APB1LENR_USART2EN_Msk
#define RCC_APB1LENR_USART3EN_Msk (0x1UL << RCC_APB1LENR_USART3EN_Pos)
#define RCC_APB1LENR_USART3EN RCC_APB1LENR_USART3EN_Msk
#define RCC_APB1LENR_UART4EN_Msk (0x1UL << RCC_APB1LENR_UART4EN_Pos)
#define RCC_APB1LENR_UART4EN RCC_APB1LENR_UART4EN_Msk
#define RCC_APB1LENR_UART5EN_Msk (0x1UL << RCC_APB1LENR_UART5EN_Pos)
#define RCC_APB1LENR_UART5EN RCC_APB1LENR_UART5EN_Msk
#define RCC_APB1LENR_I2C1EN_Msk (0x1UL << RCC_APB1LENR_I2C1EN_Pos)
#define RCC_APB1LENR_I2C1EN RCC_APB1LENR_I2C1EN_Msk
#define RCC_APB1LENR_I2C2EN_Msk (0x1UL << RCC_APB1LENR_I2C2EN_Pos)
#define RCC_APB1LENR_I2C2EN RCC_APB1LENR_I2C2EN_Msk
#define RCC_APB1LENR_I2C3EN_Msk (0x1UL << RCC_APB1LENR_I2C3EN_Pos)
#define RCC_APB1LENR_I2C3EN RCC_APB1LENR_I2C3EN_Msk
#define RCC_APB1LENR_UART7EN_Msk (0x1UL << RCC_APB1LENR_UART7EN_Pos)
#define RCC_APB1LENR_UART7EN RCC_APB1LENR_UART7EN_Msk
#define RCC_APB1LENR_UART8EN_Msk (0x1UL << RCC_APB1LENR_UART8EN_Pos)
#define RCC_APB1LENR_UART8EN RCC_APB1LENR_UART8EN_Msk
#define RCC_APB1HENR_FDCANEN_Msk (0x1UL << RCC_APB1HENR_FDCANEN_Pos)
#define RCC_APB1HENR_FDCANEN RCC_APB1HENR_FDCANEN_Msk
#define RCC_APB2ENR_USART1EN_Msk (0x1UL << RCC_APB2ENR_USART1EN_Pos)
#define RCC_APB2ENR_USART1EN RCC_APB2ENR_USART1EN_Msk
#define RCC_APB2ENR_USART6EN_Msk (0x1UL << RCC_APB2ENR_USART6EN_Pos)
#define RCC_APB2ENR_USART6EN RCC_APB2ENR_USART6EN_Msk
#define RCC_APB2ENR_SPI1EN_Msk (0x1UL << RCC_APB2ENR_SPI1EN_Pos)
#define RCC_APB2ENR_SPI1EN RCC_APB2ENR_SPI1EN_Msk
#define RCC_APB2ENR_SPI4EN_Msk (0x1UL << RCC_APB2ENR_SPI4EN_Pos)
#define RCC_APB2ENR_SPI4EN RCC_APB2ENR_SPI4EN_Msk
#define RCC_APB2ENR_SPI5EN_Msk (0x1UL << RCC_APB2ENR_SPI5EN_Pos)
#define RCC_APB2ENR_SPI5EN RCC_APB2ENR_SPI5EN_Msk
#define RCC_APB4ENR_SYSCFGEN_Msk (0x1UL << RCC_APB4ENR_SYSCFGEN_Pos)
#define RCC_APB4ENR_SYSCFGEN RCC_APB4ENR_SYSCFGEN_Msk
#define RCC_APB4ENR_SPI6EN_Msk (0x1UL << RCC_APB4ENR_SPI6EN_Pos)
#define RCC_APB4ENR_SPI6EN RCC_APB4ENR_SPI6EN_Msk
#define RCC_APB4ENR_I2C4EN_Msk (0x1UL << RCC_APB4ENR_I2C4EN_Pos)
#define RCC_APB4ENR_I2C4EN RCC_APB4ENR_I2C4EN_Msk
#define RCC_AHB1RSTR_DMA1RST_Msk (0x1UL << RCC_AHB1RSTR_DMA1RST_Pos)
#define RCC_AHB1RSTR_DMA1RST RCC_AHB1RSTR_DMA1RST_Msk
#define RCC_AHB1RSTR_DMA2RST_Msk (0x1UL << RCC_AHB1RSTR_DMA2RST_Pos)
#define RCC_AHB1RSTR_DMA2RST RCC_AHB1RSTR_DMA2RST_Msk
#define RCC_AHB4RSTR_GPIOARST_Msk (0x1UL << RCC_AHB4RSTR_GPIOARST_Pos)
#define RCC_AHB4RSTR_GPIOARST RCC_AHB4RSTR_GPIOARST_Msk
#define RCC_AHB4RSTR_GPIOBRST_Msk (0x1UL << RCC_AHB4RSTR_GPIOBRST_Pos)
#define RCC_AHB4RSTR_GPIOBRST RCC_AHB4RSTR_GPIOBRST_Msk
#define RCC_AHB4RSTR_GPIOCRST_Msk (0x1UL << RCC_AHB4RSTR_GPIOCRST_Pos)
#define RCC_AHB4RSTR_GPIOCRST RCC_AHB4RSTR_GPIOCRST_Msk
#define RCC_AHB4RSTR_GPIODRST_Msk (0x1UL << RCC_AHB4RSTR_GPIODRST_Pos)
#define RCC_AHB4RSTR_GPIODRST RCC_AHB4RSTR_GPIODRST_Msk
#define RCC_AHB4RSTR_GPIOERST_Msk (0x1UL << RCC_AHB4RSTR_GPIOERST_Pos)
#define RCC_AHB4RSTR_GPIOERST RCC_AHB4RSTR_GPIOERST_Msk
#define RCC_AHB4RSTR_GPIOFRST_Msk (0x1UL << RCC_AHB4RSTR_GPIOFRST_Pos)
#define RCC_AHB4RSTR_GPIOFRST RCC_AHB4RSTR_GPIOFRST_Msk
#define RCC_AHB4RSTR_GPIOGRST_Msk (0x1UL << RCC_AHB4RSTR_GPIOGRST_Pos)
#define RCC_AHB4RSTR_GPIOGRST RCC_AHB4RSTR_GPIOGRST_Msk
#define RCC_AHB4RSTR_GPIOHRST_Msk (0x1UL << RCC_AHB4RSTR_GPIOHRST_Pos)
#define RCC_AHB4RSTR_GPIOHRST RCC_AHB4RSTR_GPIOHRST_Msk
#define RCC_AHB4RSTR_GPIOIRST_Msk (0x1UL << RCC_AHB4RSTR_GPIOIRST_Pos)
#define RCC_AHB4RSTR_GPIOIRST RCC_AHB4RSTR_GPIOIRST_Msk
#define RCC_AHB4RSTR_GPIOJRST_Msk (0x1UL << RCC_AHB4RSTR_GPIOJRST_Pos)
#define RCC_AHB4RSTR_GPIOJRST RCC_AHB4RSTR_GPIOJRST_Msk
#define RCC_AHB4RSTR_GPIOKRST_Msk (0x1UL << RCC_AHB4RSTR_GPIOKRST_Pos)
#define RCC_AHB4RSTR_GPIOKRST RCC_AHB4RSTR_GPIOKRST_Msk
#define RCC_AHB4RSTR_BDMARST_Msk (0x1UL << RCC_AHB4RSTR_BDMARST_Pos)
#define RCC_AHB4RSTR_BDMARST RCC_AHB4RSTR_BDMARST_Msk
#define RCC_APB1LRSTR_SPI2RST_Msk (0x1UL << RCC_APB1LRSTR_SPI2RST_Pos)
#define RCC_APB1LRSTR_SPI2RST RCC_APB1LRSTR_SPI2RST_Msk
#define RCC_APB1LRSTR_SPI3RST_Msk (0x1UL << RCC_APB1LRSTR_SPI3RST_Pos)
#define RCC_APB1LRSTR_SPI3RST RCC_APB1LRSTR_SPI3RST_Msk
#define RCC_APB1LRSTR_USART2RST_Msk (0x1UL << RCC_APB1LRSTR_USART2RST_Pos)
#define RCC_APB1LRSTR_USART2RST RCC_APB1LRSTR_USART2RST_Msk
#define RCC_APB1LRSTR_USART3RST_Msk (0x1UL << RCC_APB1LRSTR_USART3RST_Pos)
#define RCC_APB1LRSTR_USART3RST RCC_APB1LRSTR_USART3RST_Msk
#define RCC_APB1LRSTR_UART4RST_Msk (0x1UL << RCC_APB1LRSTR_UART4RST_Pos)
#define RCC_APB1LRSTR_UART4RST RCC_APB1LRSTR_UART4RST_Msk
#define RCC_APB1LRSTR_UART5RST_Msk (0x1UL << RCC_APB1LRSTR_UART5RST_Pos)
#define RCC_APB1LRSTR_UART5RST RCC_APB1LRSTR_UART5RST_Msk
#define RCC_APB1LRSTR_I2C1RST_Msk (0x1UL << RCC_APB1LRSTR_I2C1RST_Pos)
#define RCC_APB1LRSTR_I2C1RST RCC_APB1LRSTR_I2C1RST_Msk
#define RCC_APB1LRSTR_I2C2RST_Msk (0x1UL << RCC_APB1LRSTR_I2C2RST_Pos)
#define RCC_APB1LRSTR_I2C2RST RCC_APB1LRSTR_I2C2RST_Msk
#define RCC_APB1LRSTR_I2C3RST_Msk (0x1UL << RCC_APB1LRSTR_I2C3RST_Pos)
#define RCC_APB1LRSTR_I2C3RST RCC_APB1LRSTR_I2C3RST_Msk
#define RCC_APB1LRSTR_UART7RST_Msk (0x1UL << RCC_APB1LRSTR_UART7RST_Pos)
#define RCC_APB1LRSTR_UART7RST RCC_APB1LRSTR_UART7RST_Msk
#define RCC_APB1LRSTR_UART8RST_Msk (0x1UL << RCC_APB1LRSTR_UART8RST_Pos)
#define RCC_APB1LRSTR_UART8RST RCC_APB1LRSTR_UART8RST_Msk
#define RCC_APB1HRSTR_FDCANRST_Msk (0x1UL << RCC_APB1HRSTR_FDCANRST_Pos)
#define RCC_APB1HRSTR_FDCANRST RCC_APB1HRSTR_FDCANRST_Msk
#define RCC_APB2RSTR_USART1RST_Msk (0x1UL << RCC_APB2RSTR_USART1RST_Pos)
#define RCC_APB2RSTR_USART1RST RCC_APB2RSTR_USART1RST_Msk
#define RCC_APB2RSTR_USART6RST_Msk (0x1UL << RCC_APB2RSTR_USART6RST_Pos)
#define RCC_APB2RSTR_USART6RST RCC_APB2RSTR_USART6RST_Msk
#define RCC_APB2RSTR_SPI1RST_Msk (0x1UL << RCC_APB2RSTR_SPI1RST_Pos)
#define RCC_APB2RSTR_SPI1RST RCC_APB2RSTR_SPI1RST_Msk
#define RCC_APB2RSTR_SPI4RST_Msk (0x1UL << RCC_APB2RSTR_SPI4RST_Pos)
#define RCC_APB2RSTR_SPI4RST RCC_APB2RSTR_SPI4RST_Msk
#define RCC_APB2RSTR_SPI5RST_Msk (0x1UL << RCC_APB2RSTR_SPI5RST_Pos)
#define RCC_APB2RSTR_SPI5RST RCC_APB2RSTR_SPI5RST_Msk
#define RCC_APB4RSTR_SYSCFGRST_Msk (0x1UL << RCC_APB4RSTR_SYSCFGRST_Pos)
#define RCC_APB4RSTR_SYSCFGRST RCC_APB4RSTR_SYSCFGRST_Msk
#define RCC_APB4RSTR_SPI6RST_Msk (0x1UL << RCC_APB4RSTR_SPI6RST_Pos)
#define RCC_APB4RSTR_SPI6RST RCC_APB4RSTR_SPI6RST_Msk
#define RCC_APB4RSTR_I2C4RST_Msk (0x1UL << RCC_APB4RSTR_I2C4RST_Pos)
#define RCC_APB4RSTR_I2C4RST RCC_APB4RSTR_I2C4RST_Msk
#define USART_CR1_UESM_Msk (0x1UL << USART_CR1_UESM_Pos)
#define USART_CR1_UESM USART_CR1_UESM_Msk
#define USART_CR1_IDLEIE USART_CR1_IDLEIE_Msk
#define USART_CR1_TCIE USART_CR1_TCIE_Msk
#define USART_CR1_PEIE USART_CR1_PEIE_Msk
#define USART_CR1_PS USART_CR1_PS_Msk
#define USART_CR1_PCE USART_CR1_PCE_Msk
#define USART_CR1_WAKE_Msk (0x1UL << USART_CR1_WAKE_Pos)
#define USART_CR1_WAKE USART_CR1_WAKE_Msk
#define USART_CR1_M USART_CR1_M_Msk
#define USART_CR1_M0 USART_CR1_M0_Msk
#define USART_CR1_MME_Msk (0x1UL << USART_CR1_MME_Pos)
#define USART_CR1_MME USART_CR1_MME_Msk
#define USART_CR1_CMIE_Msk (0x1UL << USART_CR1_CMIE_Pos)
#define USART_CR1_CMIE USART_CR1_CMIE_Msk
#define USART_CR1_M1 USART_CR1_M1_Msk
#define USART_CR2_STOP USART_CR2_STOP_Msk
#define USART_CR2_STOP_0 (0x1UL << USART_CR2_STOP_Pos)
#define USART_CR2_STOP_1 (0x2UL << USART_CR2_STOP_Pos)
#define USART_CR3_EIE USART_CR3_EIE_Msk
#define USART_CR3_DMAR USART_CR3_DMAR_Msk
#define USART_CR3_DMAT USART_CR3_DMAT_Msk
#define USART_CR3_RTSE_Msk (0x1UL << USART_CR3_RTSE_Pos)
#define USART_CR3_RTSE USART_CR3_RTSE_Msk
#define USART_CR3_CTSE_Msk (0x1UL << USART_CR3_CTSE_Pos)
#define USART_CR3_CTSE USART_CR3_CTSE_Msk
#define USART_CR3_CTSIE_Msk (0x1UL << USART_CR3_CTSIE_Pos)
#define USART_CR3_CTSIE USART_CR3_CTSIE_Msk
#define USART_CR3_ONEBIT_Msk (0x1UL << USART_CR3_ONEBIT_Pos)
#define USART_CR3_ONEBIT USART_CR3_ONEBIT_Msk
#define USART_RQR_RXFRQ USART_RQR_RXFRQ_Msk
#define USART_RQR_TXFRQ USART_RQR_TXFRQ_Msk
#define USART_ISR_BUSY USART_ISR_BUSY_Msk
#define USART_ISR_TEACK USART_ISR_TEACK_Msk
#define USART_ISR_REACK USART_ISR_REACK_Msk
#define USART_ICR_PECF USART_ICR_PECF_Msk
#define USART_ICR_FECF USART_ICR_FECF_Msk
#define USART_ICR_NECF USART_ICR_NECF_Msk
#define USART_ICR_ORECF USART_ICR_ORECF_Msk
#define USART_ICR_IDLECF USART_ICR_IDLECF_Msk
#define USART_ICR_TCCF USART_ICR_TCCF_Msk
#define USART_ICR_LBDCF USART_ICR_LBDCF_Msk
#define USART_ICR_CTSCF USART_ICR_CTSCF_Msk
#define USART_ICR_RTOCF USART_ICR_RTOCF_Msk
#define USART_ICR_EOBCF USART_ICR_EOBCF_Msk
#define USART_ICR_CMCF USART_ICR_CMCF_Msk
#define USART_ICR_WUCF USART_ICR_WUCF_Msk
#define USART_PRESC_PRESCALER USART_PRESC_PRESCALER_Msk
#define USART_PRESC_PRESCALER_0 (0x1UL << USART_PRESC_PRESCALER_Pos)
#define USART_PRESC_PRESCALER_1 (0x2UL << USART_PRESC_PRESCALER_Pos)
#define USART_PRESC_PRESCALER_2 (0x4UL << USART_PRESC_PRESCALER_Pos)
#define USART_PRESC_PRESCALER_3 (0x8UL << USART_PRESC_PRESCALER_Pos)

#ifdef __cplusplus
}
#endif

#endif /* MDRV_SHADOW_STM32H743XX_H */
