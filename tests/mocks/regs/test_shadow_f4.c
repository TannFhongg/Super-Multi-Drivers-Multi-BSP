#include "mdrv_cmsis.h"
#include "mdrv_reg_shim.h"
#include "mdrv_shadow_f4.h"
#include "mdrv_test.h"
#include "rcc_periph.h"
#include "reg.h"

#if !defined(USART_CR1_OVER8)
#error "STM32F411xE must define USART_CR1_OVER8"
#endif

static void test_f4_rcc_and_reset_values(void) {
    mdrv_reg_shim_reset();
    mdrv_shadow_f4_reset();
    mdrv_shadow_f4_attach();

    MDRV_TEST_ASSERT_TRUE(rcc_periph_enable(RCC_PERIPH_USART1));
    MDRV_TEST_ASSERT_TRUE(rcc_periph_enable(RCC_PERIPH_USART2));
    MDRV_TEST_ASSERT_TRUE(rcc_periph_enable(RCC_PERIPH_USART6));
    MDRV_TEST_ASSERT_TRUE(rcc_periph_enable(RCC_PERIPH_DMA1));
    MDRV_TEST_ASSERT_TRUE(rcc_periph_enable(RCC_PERIPH_DMA2));

    /* BlackPill F411 lacks CAN1/FDCAN/USART3/UART4 */
    MDRV_TEST_ASSERT_FALSE(rcc_periph_enable(RCC_PERIPH_CAN1));
    MDRV_TEST_ASSERT_FALSE(rcc_periph_enable(RCC_PERIPH_FDCAN));
    MDRV_TEST_ASSERT_FALSE(rcc_periph_enable(RCC_PERIPH_USART3));
    MDRV_TEST_ASSERT_FALSE(rcc_periph_enable(RCC_PERIPH_UART4));

    /* DMA_SxFCR resets to 0x21 (RM0383 §9.5.10) */
    MDRV_TEST_ASSERT_EQ_U32(0x21U, reg_read32(&DMA2_Stream0->FCR));
    reg_write32(&DMA2_Stream0->FCR, 0x07U);
    MDRV_TEST_ASSERT_TRUE(rcc_periph_reset_pulse(RCC_PERIPH_DMA2));
    MDRV_TEST_ASSERT_EQ_U32(0x21U, reg_read32(&DMA2_Stream0->FCR));

    /* OVER8 bit is writable on USART6 */
    reg_write32(&USART6->CR1, USART_CR1_OVER8_Msk | USART_CR1_UE_Msk | USART_CR1_TE_Msk);
    MDRV_TEST_ASSERT_TRUE((reg_read32(&USART6->CR1) & USART_CR1_OVER8_Msk) != 0U);
    MDRV_TEST_ASSERT_TRUE(rcc_periph_reset_pulse(RCC_PERIPH_USART6));
    MDRV_TEST_ASSERT_EQ_U32(USART_SR_TXE_Msk | USART_SR_TC_Msk, reg_read32(&USART6->SR));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&USART6->CR1));
}

static void test_f4_dma1_mem2mem_rejected_dma2_succeeds(void) {
    static const uint8_t src[8] = {1U, 2U, 3U, 4U, 5U, 6U, 7U, 8U};
    uint8_t dst[8] = {0U};

    mdrv_reg_shim_reset();
    mdrv_shadow_f4_reset();
    mdrv_shadow_f4_attach();

    MDRV_TEST_ASSERT_TRUE(rcc_periph_enable(RCC_PERIPH_DMA1));
    MDRV_TEST_ASSERT_TRUE(rcc_periph_enable(RCC_PERIPH_DMA2));

    /* RM0383 §9.3.6: DMA1 cannot perform memory-to-memory transfers */
    reg_write32(&DMA1_Stream0->CR, (2U << DMA_SxCR_DIR_Pos) | DMA_SxCR_EN_Msk);
    MDRV_TEST_ASSERT_EQ_U32(1U, mdrv_shadow_f4_dma_ctl(0U, 0U)->mem2mem_invalid_ctrl_count);
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&DMA1_Stream0->CR) & DMA_SxCR_EN_Msk);
    MDRV_TEST_ASSERT_TRUE((reg_read32(&DMA1->LISR) & (1U << DMA_LISR_TEIF0_Pos)) != 0U);
    reg_write32(&DMA1->LIFCR, (1U << DMA_LISR_TEIF0_Pos));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&DMA1->LIFCR));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&DMA1->LISR) & (1U << DMA_LISR_TEIF0_Pos));

    /* DMA2 Stream 5 (high bank -> HISR/HIFCR) executes MEM2MEM cleanly */
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f4_dma_bind_mem2mem(1U, 5U, src, dst, sizeof(src)));
    reg_write32(&DMA2_Stream5->NDTR, (uint32_t)sizeof(src));
    reg_write32(&DMA2_Stream5->CR, (2U << DMA_SxCR_DIR_Pos) | DMA_SxCR_MINC_Msk | DMA_SxCR_EN_Msk);
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f4_dma_step(1U, 5U, 4U));
    MDRV_TEST_ASSERT_TRUE((reg_read32(&DMA2->HISR) & (1U << DMA_HISR_HTIF5_Pos)) != 0U);
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f4_dma_step(1U, 5U, 4U));
    MDRV_TEST_ASSERT_TRUE((reg_read32(&DMA2->HISR) & (1U << DMA_HISR_TCIF5_Pos)) != 0U);
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&DMA2_Stream5->NDTR));
    /* RM0383 §9.3.14: non-circular normal completion clears EN by hardware. */
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&DMA2_Stream5->CR) & DMA_SxCR_EN_Msk);
    MDRV_TEST_ASSERT_FALSE(mdrv_shadow_f4_dma_step(1U, 5U, 1U));
    MDRV_TEST_ASSERT_MEM_EQ(src, dst, sizeof(src));

    reg_write32(&DMA2->HIFCR, (1U << DMA_HISR_HTIF5_Pos) | (1U << DMA_HISR_TCIF5_Pos));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&DMA2->HIFCR));
    MDRV_TEST_ASSERT_EQ_U32(
        0U, reg_read32(&DMA2->HISR) & ((1U << DMA_HISR_HTIF5_Pos) | (1U << DMA_HISR_TCIF5_Pos)));
}

static void test_f4_uart_dma_loopback_and_en_clear_delay(void) {
    uint8_t tx_buf[4] = {0xAAU, 0xBBU, 0xCCU, 0xDDU};
    uint8_t rx_buf[4] = {0U};

    mdrv_reg_shim_reset();
    mdrv_shadow_f4_reset();
    mdrv_shadow_f4_attach();

    MDRV_TEST_ASSERT_TRUE(rcc_periph_enable(RCC_PERIPH_USART1));
    MDRV_TEST_ASSERT_TRUE(rcc_periph_enable(RCC_PERIPH_DMA2));
    mdrv_shadow_f4_uart_set_loopback(0U, true);

    /* USART1_TX = DMA2 Stream 7 ch4; USART1_RX = DMA2 Stream 2 ch4 */
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f4_dma_bind_uart(1U, 7U, 0U));
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f4_dma_bind_mem(1U, 7U, tx_buf, sizeof(tx_buf)));
    reg_write32(&DMA2_Stream7->NDTR, (uint32_t)sizeof(tx_buf));
    reg_write32(&DMA2_Stream7->CR,
                (4U << DMA_SxCR_CHSEL_Pos) | (1U << DMA_SxCR_DIR_Pos) | DMA_SxCR_EN_Msk);
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f4_dma_step(1U, 7U, sizeof(tx_buf)));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&DMA2_Stream7->NDTR));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&DMA2_Stream7->CR) & DMA_SxCR_EN_Msk);

    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f4_dma_bind_uart(1U, 2U, 0U));
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f4_dma_bind_mem(1U, 2U, rx_buf, sizeof(rx_buf)));
    reg_write32(&DMA2_Stream2->NDTR, (uint32_t)sizeof(rx_buf));
    reg_write32(&DMA2_Stream2->CR, (4U << DMA_SxCR_CHSEL_Pos) | DMA_SxCR_EN_Msk);
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f4_dma_step(1U, 2U, sizeof(rx_buf)));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&DMA2_Stream2->NDTR));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&DMA2_Stream2->CR) & DMA_SxCR_EN_Msk);
    MDRV_TEST_ASSERT_MEM_EQ(tx_buf, rx_buf, sizeof(tx_buf));

    /* Verify delayed EN clear on an active stream + non-restart + disabled config write */
    reg_write32(&DMA2_Stream2->NDTR, (uint32_t)sizeof(rx_buf));
    reg_set_bits32(&DMA2_Stream2->CR, DMA_SxCR_EN_Msk);
    mdrv_shadow_f4_dma_set_en_clear_delay(1U, 2U, 2U);
    reg_clear_bits32(&DMA2_Stream2->CR, DMA_SxCR_EN_Msk);
    MDRV_TEST_ASSERT_TRUE((reg_read32(&DMA2_Stream2->CR) & DMA_SxCR_EN_Msk) != 0U);
    reg_write32(&DMA2_Stream2->CR, 4U << DMA_SxCR_CHSEL_Pos);
    MDRV_TEST_ASSERT_TRUE((reg_read32(&DMA2_Stream2->CR) & DMA_SxCR_EN_Msk) != 0U);
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&DMA2_Stream2->CR) & DMA_SxCR_EN_Msk);

    /* Reconfiguring CR with EN=0 while already disabled must not set EN or block NDTR */
    reg_write32(&DMA2_Stream2->CR, 4U << DMA_SxCR_CHSEL_Pos);
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&DMA2_Stream2->CR) & DMA_SxCR_EN_Msk);
    reg_write32(&DMA2_Stream2->NDTR, 5U);
    MDRV_TEST_ASSERT_EQ_U32(5U, reg_read32(&DMA2_Stream2->NDTR));

    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f4_dma_inject_error(1U, 2U, (1U << 3U)));
    MDRV_TEST_ASSERT_TRUE((reg_read32(&DMA2->LISR) & (1U << DMA_LISR_TEIF2_Pos)) != 0U);
}

static void test_f4_dma_programmed_ndtr_partial_rearm_and_circular(void) {
    static const uint8_t src[8] = {0x10U, 0x20U, 0x30U, 0x40U, 0xF1U, 0xF2U, 0xF3U, 0xF4U};
    static const uint8_t guard[4] = {0xCCU, 0xCCU, 0xCCU, 0xCCU};
    uint8_t dst[8] = {0xCCU, 0xCCU, 0xCCU, 0xCCU, 0xCCU, 0xCCU, 0xCCU, 0xCCU};
    uint8_t tx_buf[8] = {0xA1U, 0xA2U, 0xA3U, 0xA4U, 0x51U, 0x52U, 0x53U, 0x54U};
    uint8_t tx_cap[8] = {0U};
    const uint32_t htif5 = 1U << DMA_HISR_HTIF5_Pos;
    const uint32_t tcif5 = 1U << DMA_HISR_TCIF5_Pos;
    const uint32_t htif7 = 1U << DMA_HISR_HTIF7_Pos;
    const uint32_t tcif7 = 1U << DMA_HISR_TCIF7_Pos;

    mdrv_reg_shim_reset();
    mdrv_shadow_f4_reset();
    mdrv_shadow_f4_attach();
    MDRV_TEST_ASSERT_TRUE(rcc_periph_enable(RCC_PERIPH_DMA2));
    MDRV_TEST_ASSERT_TRUE(rcc_periph_enable(RCC_PERIPH_USART1));

    /* 4 programmed bytes over 8-byte bound buffer with split steps */
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f4_dma_bind_mem2mem(1U, 5U, src, dst, sizeof(dst)));
    reg_write32(&DMA2_Stream5->NDTR, 4U);
    reg_write32(&DMA2_Stream5->CR, (2U << DMA_SxCR_DIR_Pos) | DMA_SxCR_MINC_Msk | DMA_SxCR_EN_Msk);
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f4_dma_step(1U, 5U, 1U));
    MDRV_TEST_ASSERT_EQ_U32(3U, reg_read32(&DMA2_Stream5->NDTR));
    MDRV_TEST_ASSERT_TRUE((reg_read32(&DMA2_Stream5->CR) & DMA_SxCR_EN_Msk) != 0U);
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&DMA2->HISR) & (htif5 | tcif5));
    /* RM0383 §9.5.6: NDTR is read-only while EN=1. */
    reg_write32(&DMA2_Stream5->NDTR, 8U);
    MDRV_TEST_ASSERT_EQ_U32(3U, reg_read32(&DMA2_Stream5->NDTR));

    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f4_dma_step(1U, 5U, 1U));
    MDRV_TEST_ASSERT_EQ_U32(2U, reg_read32(&DMA2_Stream5->NDTR));
    MDRV_TEST_ASSERT_TRUE((reg_read32(&DMA2->HISR) & htif5) != 0U);
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&DMA2->HISR) & tcif5);

    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f4_dma_step(1U, 5U, 2U));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&DMA2_Stream5->NDTR));
    MDRV_TEST_ASSERT_TRUE((reg_read32(&DMA2->HISR) & tcif5) != 0U);
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&DMA2_Stream5->CR) & DMA_SxCR_EN_Msk);
    MDRV_TEST_ASSERT_MEM_EQ(src, dst, 4U);
    MDRV_TEST_ASSERT_MEM_EQ(guard, &dst[4], 4U);

    /* Rearm immediately (EN already auto-cleared to 0) with 2 bytes */
    reg_write32(&DMA2->HIFCR, htif5 | tcif5);
    dst[0] = 0U;
    dst[1] = 0U;
    dst[2] = 0xCCU;
    reg_write32(&DMA2_Stream5->NDTR, 2U);
    reg_set_bits32(&DMA2_Stream5->CR, DMA_SxCR_EN_Msk);
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f4_dma_step(1U, 5U, 1U));
    MDRV_TEST_ASSERT_EQ_U32(1U, reg_read32(&DMA2_Stream5->NDTR));
    MDRV_TEST_ASSERT_TRUE((reg_read32(&DMA2->HISR) & htif5) != 0U);
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f4_dma_step(1U, 5U, 1U));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&DMA2_Stream5->NDTR));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&DMA2_Stream5->CR) & DMA_SxCR_EN_Msk);
    MDRV_TEST_ASSERT_MEM_EQ(src, dst, 2U);
    MDRV_TEST_ASSERT_EQ_U32(0xCCU, (uint32_t)dst[2]);

    /* Circular mode keeps EN=1 and reloads programmed NDTR=4 (not bound mem_len=8) */
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f4_dma_bind_uart(1U, 7U, 0U));
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f4_dma_bind_mem(1U, 7U, tx_buf, sizeof(tx_buf)));
    reg_write32(&DMA2_Stream7->NDTR, 4U);
    reg_write32(&DMA2_Stream7->CR, (4U << DMA_SxCR_CHSEL_Pos) | (1U << DMA_SxCR_DIR_Pos) |
                                        DMA_SxCR_CIRC_Msk | DMA_SxCR_EN_Msk);
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f4_dma_step(1U, 7U, 2U));
    MDRV_TEST_ASSERT_EQ_U32(2U, reg_read32(&DMA2_Stream7->NDTR));
    MDRV_TEST_ASSERT_TRUE((reg_read32(&DMA2->HISR) & htif7) != 0U);
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f4_dma_step(1U, 7U, 2U));
    MDRV_TEST_ASSERT_EQ_U32(4U, reg_read32(&DMA2_Stream7->NDTR));
    MDRV_TEST_ASSERT_TRUE((reg_read32(&DMA2->HISR) & tcif7) != 0U);
    MDRV_TEST_ASSERT_TRUE((reg_read32(&DMA2_Stream7->CR) & DMA_SxCR_EN_Msk) != 0U);
    reg_write32(&DMA2->HIFCR, htif7 | tcif7);
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f4_dma_step(1U, 7U, 2U));
    MDRV_TEST_ASSERT_EQ_U32(2U, reg_read32(&DMA2_Stream7->NDTR));
    MDRV_TEST_ASSERT_TRUE((reg_read32(&DMA2->HISR) & htif7) != 0U);
    MDRV_TEST_ASSERT_EQ_SIZE(6U, mdrv_shadow_uart_tx_copy(mdrv_shadow_f4_uart_ctl(0U), tx_cap, 8U));
    MDRV_TEST_ASSERT_MEM_EQ(tx_buf, tx_cap, 4U);
    MDRV_TEST_ASSERT_MEM_EQ(tx_buf, &tx_cap[4], 2U);

    /* Safety bound stops at mem_len=4 when NDTR=6 */
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f4_dma_bind_mem2mem(1U, 5U, src, dst, 4U));
    reg_write32(&DMA2_Stream5->NDTR, 6U);
    reg_set_bits32(&DMA2_Stream5->CR, DMA_SxCR_EN_Msk);
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f4_dma_step(1U, 5U, 6U));
    MDRV_TEST_ASSERT_EQ_U32(2U, reg_read32(&DMA2_Stream5->NDTR));
    MDRV_TEST_ASSERT_TRUE((reg_read32(&DMA2_Stream5->CR) & DMA_SxCR_EN_Msk) != 0U);
}

static void test_f4_shadow_layout_offsets_and_bounds(void) {
    uint32_t host_word = 0xCAFEBABEU;
    const uintptr_t bank = (uintptr_t)&g_mdrv_shadow_f4;
    const uintptr_t bank_end = bank + sizeof(g_mdrv_shadow_f4);

    mdrv_reg_shim_reset();
    mdrv_shadow_f4_reset();
    mdrv_shadow_f4_attach();

    /* RM0383 §9.5 / vendored CMSIS: DMA2 = DMA1 + 0x400; streams at +0x10, stride 0x18. */
    MDRV_TEST_ASSERT_EQ_U32(0x400U, (uint32_t)(DMA2_BASE - DMA1_BASE));
    MDRV_TEST_ASSERT_EQ_U32(0x10U, (uint32_t)(DMA1_Stream0_BASE - DMA1_BASE));
    MDRV_TEST_ASSERT_EQ_U32(0x18U, (uint32_t)(DMA1_Stream1_BASE - DMA1_Stream0_BASE));
    MDRV_TEST_ASSERT_EQ_U32(0x10U + (7U * 0x18U), (uint32_t)(DMA1_Stream7_BASE - DMA1_BASE));
    MDRV_TEST_ASSERT_EQ_U32(0x10U, (uint32_t)(DMA2_Stream0_BASE - DMA2_BASE));
    MDRV_TEST_ASSERT_EQ_U32(0x10U + (7U * 0x18U), (uint32_t)(DMA2_Stream7_BASE - DMA2_BASE));

    MDRV_TEST_ASSERT_TRUE((RCC_BASE >= bank) && (RCC_BASE + sizeof(RCC_TypeDef) <= bank_end));
    MDRV_TEST_ASSERT_TRUE((DMA1_BASE >= bank) && (DMA1_BASE + sizeof(DMA_TypeDef) <= bank_end));
    MDRV_TEST_ASSERT_TRUE((DMA2_BASE >= bank) && (DMA2_BASE + sizeof(DMA_TypeDef) <= bank_end));
    MDRV_TEST_ASSERT_TRUE((DMA1_Stream7_BASE >= bank) &&
                          (DMA1_Stream7_BASE + sizeof(DMA_Stream_TypeDef) <= bank_end));
    MDRV_TEST_ASSERT_TRUE((DMA2_Stream7_BASE >= bank) &&
                          (DMA2_Stream7_BASE + sizeof(DMA_Stream_TypeDef) <= bank_end));
    MDRV_TEST_ASSERT_TRUE((USART1_BASE >= bank) && (USART1_BASE + sizeof(USART_TypeDef) <= bank_end));
    MDRV_TEST_ASSERT_TRUE((USART2_BASE >= bank) && (USART2_BASE + sizeof(USART_TypeDef) <= bank_end));
    MDRV_TEST_ASSERT_TRUE((USART6_BASE >= bank) && (USART6_BASE + sizeof(USART_TypeDef) <= bank_end));

    reg_write32(&host_word, 0x12345678U);
    MDRV_TEST_ASSERT_EQ_U32(0xCAFEBABEU, host_word);
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&host_word));
    reg_rmw32(&host_word, 0U, 0xFFFFFFFFU);
    MDRV_TEST_ASSERT_EQ_U32(0xCAFEBABEU, host_word);
    MDRV_TEST_ASSERT_EQ_SIZE(3U, mdrv_reg_shim_oob_count());
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_reg_shim_log_count());
}

int main(void) {
    const mdrv_test_case_t cases[] = {
        {"f4_rcc_and_reset_values", test_f4_rcc_and_reset_values},
        {"f4_dma1_mem2mem_rejected_dma2_succeeds", test_f4_dma1_mem2mem_rejected_dma2_succeeds},
        {"f4_uart_dma_loopback_and_en_clear_delay", test_f4_uart_dma_loopback_and_en_clear_delay},
        {"f4_dma_programmed_ndtr_partial_rearm_and_circular",
         test_f4_dma_programmed_ndtr_partial_rearm_and_circular},
        {"f4_shadow_layout_offsets_and_bounds", test_f4_shadow_layout_offsets_and_bounds},
    };
    return mdrv_test_run_all(cases, sizeof(cases) / sizeof(cases[0]), "shadow_f4_c11");
}
