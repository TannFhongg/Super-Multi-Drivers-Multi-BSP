#include "mdrv_cmsis.h"
#include "mdrv_reg_shim.h"
#include "mdrv_shadow_h7.h"
#include "mdrv_test.h"
#include "rcc_periph.h"
#include "reg.h"

static void test_h7_rcc_all_uarts_and_absent_periphs(void) {
    static const rcc_periph_t k_uarts[8] = {
        RCC_PERIPH_USART1, RCC_PERIPH_USART2, RCC_PERIPH_USART3, RCC_PERIPH_UART4,
        RCC_PERIPH_UART5,  RCC_PERIPH_USART6, RCC_PERIPH_UART7,  RCC_PERIPH_UART8,
    };

    mdrv_reg_shim_reset();
    mdrv_shadow_h7_reset();
    mdrv_shadow_h7_attach();

    for (uint32_t i = 0U; i < 8U; i++) {
        MDRV_TEST_ASSERT_TRUE(rcc_periph_enable(k_uarts[i]));
        MDRV_TEST_ASSERT_TRUE(mdrv_shadow_h7_uart_clock_enabled(i));
    }
    MDRV_TEST_ASSERT_TRUE(rcc_periph_enable(RCC_PERIPH_DMA1));
    MDRV_TEST_ASSERT_TRUE(rcc_periph_enable(RCC_PERIPH_DMA2));
    MDRV_TEST_ASSERT_TRUE(rcc_periph_enable(RCC_PERIPH_BDMA));
    MDRV_TEST_ASSERT_TRUE(rcc_periph_enable(RCC_PERIPH_FDCAN));
    MDRV_TEST_ASSERT_FALSE(rcc_periph_enable(RCC_PERIPH_CAN1));
    MDRV_TEST_ASSERT_FALSE(rcc_periph_enable(RCC_PERIPH_AFIO));

    reg_write32(&UART8->PRESC, 6U);
    MDRV_TEST_ASSERT_TRUE(rcc_periph_reset_pulse(RCC_PERIPH_UART8));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&UART8->PRESC));
    MDRV_TEST_ASSERT_EQ_U32(USART_ISR_TXE_TXFNF_Msk | USART_ISR_TC_Msk, reg_read32(&UART8->ISR));
}

static void test_h7_usart_v2_presc_icr_rdr_tdr_and_acks(void) {
    mdrv_reg_shim_reset();
    mdrv_shadow_h7_reset();
    mdrv_shadow_h7_attach();

    MDRV_TEST_ASSERT_TRUE(rcc_periph_enable(RCC_PERIPH_USART1));
    mdrv_shadow_h7_uart_set_ack_delay(0U, 2U);

    reg_write32(&USART1->PRESC, 3U);
    reg_write32(&USART1->BRR, 0x0057U);
    reg_write32(&USART1->CR1, USART_CR1_UE_Msk | USART_CR1_TE_Msk | USART_CR1_RE_Msk);

    /* RM0433 §48.8.14 / §48.5.7: PRESC and BRR reject writes while UE=1 */
    reg_write32(&USART1->PRESC, 9U);
    reg_write32(&USART1->BRR, 0x0111U);
    MDRV_TEST_ASSERT_EQ_U32(3U, reg_read32(&USART1->PRESC));
    MDRV_TEST_ASSERT_EQ_U32(0x0057U, reg_read32(&USART1->BRR));
    MDRV_TEST_ASSERT_EQ_U32(1U, mdrv_shadow_h7_uart_ctl(0U)->presc_write_while_enabled_count);
    MDRV_TEST_ASSERT_EQ_U32(1U, mdrv_shadow_h7_uart_ctl(0U)->brr_write_while_enabled_count);

    /* Delayed TEACK/REACK confirmation */
    mdrv_test_tick_reset(0U);
    mdrv_test_tick_set_auto_step_ms(1U);
    MDRV_TEST_ASSERT_EQ_U32(
        1U, (uint32_t)reg_wait_bits32(&USART1->ISR, USART_ISR_TEACK_Msk | USART_ISR_REACK_Msk,
                                      USART_ISR_TEACK_Msk | USART_ISR_REACK_Msk, 5U,
                                      mdrv_test_tick_poll_ms));

    /* RDR is read-only; ICR clears error flags (RDR read alone must NOT clear them) */
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_h7_uart_inject_rx(0U, 0x7EU, MDRV_SHADOW_ERR_PE));
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_h7_uart_inject_ore(0U));
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_h7_uart_inject_idle(0U));
    reg_write32(&USART1->RDR, 0x99U);
    MDRV_TEST_ASSERT_EQ_U32(0x7EU, reg_read32(&USART1->RDR));

    uint32_t isr = reg_read32(&USART1->ISR);
    MDRV_TEST_ASSERT_TRUE((isr & USART_ISR_PE_Msk) != 0U);
    MDRV_TEST_ASSERT_TRUE((isr & USART_ISR_ORE_Msk) != 0U);
    MDRV_TEST_ASSERT_TRUE((isr & USART_ISR_IDLE_Msk) != 0U);
    MDRV_TEST_ASSERT_EQ_U32(0U, isr & USART_ISR_RXNE_RXFNE_Msk);

    reg_write32(&USART1->ICR, USART_ICR_PECF_Msk | USART_ICR_ORECF_Msk | USART_ICR_IDLECF_Msk);
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&USART1->ICR));
    MDRV_TEST_ASSERT_EQ_U32(
        0U, reg_read32(&USART1->ISR) & (USART_ISR_PE_Msk | USART_ISR_ORE_Msk | USART_ISR_IDLE_Msk));

    /* OVRDIS suppresses overrun injection */
    reg_set_bits32(&USART1->CR3, USART_CR3_OVRDIS_Msk);
    MDRV_TEST_ASSERT_FALSE(mdrv_shadow_h7_uart_inject_ore(0U));

    /* RQR.RXFRQ flushes pending RX bytes and reads back 0 */
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_h7_uart_inject_rx(0U, 0x11U, MDRV_SHADOW_ERR_NONE));
    reg_write32(&USART1->RQR, USART_RQR_RXFRQ_Msk);
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&USART1->RQR));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&USART1->ISR) & USART_ISR_RXNE_RXFNE_Msk);
}

static void test_h7_dmamux_trbuff_and_uart_dma_step(void) {
    uint8_t tx_buf[4] = {0xDEU, 0xADU, 0xBEU, 0xEFU};
    uint8_t rx_buf[4] = {0U};

    mdrv_reg_shim_reset();
    mdrv_shadow_h7_reset();
    mdrv_shadow_h7_attach();

    MDRV_TEST_ASSERT_TRUE(rcc_periph_enable(RCC_PERIPH_DMA1));
    MDRV_TEST_ASSERT_TRUE(rcc_periph_enable(RCC_PERIPH_USART1));
    mdrv_shadow_h7_uart_set_loopback(0U, true);

    /* RM0433 Table 124: usart1_rx_dma = 41, usart1_tx_dma = 42 */
    reg_write32(&DMAMUX1_Channel0->CCR, 42U);
    reg_write32(&DMAMUX1_Channel1->CCR, 41U);
    MDRV_TEST_ASSERT_EQ_U32(42U, mdrv_shadow_h7_dmamux_req_id(0U, 0U));
    MDRV_TEST_ASSERT_EQ_U32(41U, mdrv_shadow_h7_dmamux_req_id(0U, 1U));

    /* ES0392 §2.20.4: verify TRBUFF tracking */
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_h7_dma_bind_uart(0U, 0U, 0U));
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_h7_dma_bind_mem(0U, 0U, tx_buf, sizeof(tx_buf)));
    reg_write32(&DMA1_Stream0->NDTR, (uint32_t)sizeof(tx_buf));
    reg_write32(&DMA1_Stream0->CR,
                DMA_SxCR_TRBUFF_Msk | (1U << DMA_SxCR_DIR_Pos) | DMA_SxCR_EN_Msk);
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_h7_dma_trbuff_set(0U, 0U));
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_h7_dma_step(0U, 0U, sizeof(tx_buf)));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&DMA1_Stream0->NDTR));
    /* RM0433 §15.3.15 / §15.5.6: non-circular normal completion clears EN by HW. */
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&DMA1_Stream0->CR) & DMA_SxCR_EN_Msk);
    MDRV_TEST_ASSERT_FALSE(mdrv_shadow_h7_dma_step(0U, 0U, 1U));

    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_h7_dma_bind_uart(0U, 1U, 0U));
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_h7_dma_bind_mem(0U, 1U, rx_buf, sizeof(rx_buf)));
    reg_write32(&DMA1_Stream1->NDTR, (uint32_t)sizeof(rx_buf));
    reg_write32(&DMA1_Stream1->CR, DMA_SxCR_TRBUFF_Msk | DMA_SxCR_EN_Msk);
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_h7_dma_step(0U, 1U, sizeof(rx_buf)));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&DMA1_Stream1->NDTR));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&DMA1_Stream1->CR) & DMA_SxCR_EN_Msk);
    MDRV_TEST_ASSERT_FALSE(mdrv_shadow_h7_dma_step(0U, 1U, 1U));
    MDRV_TEST_ASSERT_MEM_EQ(tx_buf, rx_buf, sizeof(tx_buf));

    /* DMAMUX overrun status CSR / CFR W1C */
    mdrv_shadow_h7_dmamux_inject_overrun(1U);
    MDRV_TEST_ASSERT_TRUE((reg_read32(&DMAMUX1_ChannelStatus->CSR) & (1U << 1U)) != 0U);
    reg_write32(&DMAMUX1_ChannelStatus->CFR, (1U << 1U));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&DMAMUX1_ChannelStatus->CFR));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&DMAMUX1_ChannelStatus->CSR));
}

static void test_h7_dma_programmed_ndtr_partial_rearm_and_circular(void) {
    uint8_t tx_buf[8] = {0x11U, 0x22U, 0x33U, 0x44U, 0xD1U, 0xD2U, 0xD3U, 0xD4U};
    uint8_t rx_buf[8] = {0xBBU, 0xBBU, 0xBBU, 0xBBU, 0xBBU, 0xBBU, 0xBBU, 0xBBU};
    static const uint8_t guard[4] = {0xBBU, 0xBBU, 0xBBU, 0xBBU};
    uint8_t tx_cap[16] = {0U};
    /* RM0433 §15.5.1 LISR bit positions: stream 0 at shift 0, stream 1 at shift 6. */
    const uint32_t htif0 = 1U << 4U;
    const uint32_t tcif0 = 1U << 5U;
    const uint32_t htif1 = 1U << 10U;
    const uint32_t tcif1 = 1U << 11U;

    mdrv_reg_shim_reset();
    mdrv_shadow_h7_reset();
    mdrv_shadow_h7_attach();
    MDRV_TEST_ASSERT_TRUE(rcc_periph_enable(RCC_PERIPH_DMA1));
    MDRV_TEST_ASSERT_TRUE(rcc_periph_enable(RCC_PERIPH_USART1));
    mdrv_shadow_h7_uart_set_loopback(0U, true);

    /* 4 programmed bytes over 8-byte bound buffer with split steps */
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_h7_dma_bind_uart(0U, 0U, 0U));
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_h7_dma_bind_mem(0U, 0U, tx_buf, sizeof(tx_buf)));
    reg_write32(&DMA1_Stream0->NDTR, 4U);
    reg_write32(&DMA1_Stream0->CR,
                DMA_SxCR_TRBUFF_Msk | (1U << DMA_SxCR_DIR_Pos) | DMA_SxCR_EN_Msk);
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_h7_dma_step(0U, 0U, 1U));
    MDRV_TEST_ASSERT_EQ_U32(3U, reg_read32(&DMA1_Stream0->NDTR));
    MDRV_TEST_ASSERT_TRUE((reg_read32(&DMA1_Stream0->CR) & DMA_SxCR_EN_Msk) != 0U);
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&DMA1->LISR) & (htif0 | tcif0));
    /* RM0433 §15.5.6: NDTR is read-only while EN=1. */
    reg_write32(&DMA1_Stream0->NDTR, 8U);
    MDRV_TEST_ASSERT_EQ_U32(3U, reg_read32(&DMA1_Stream0->NDTR));

    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_h7_dma_step(0U, 0U, 1U));
    MDRV_TEST_ASSERT_EQ_U32(2U, reg_read32(&DMA1_Stream0->NDTR));
    MDRV_TEST_ASSERT_TRUE((reg_read32(&DMA1->LISR) & htif0) != 0U);
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&DMA1->LISR) & tcif0);

    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_h7_dma_step(0U, 0U, 2U));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&DMA1_Stream0->NDTR));
    MDRV_TEST_ASSERT_TRUE((reg_read32(&DMA1->LISR) & tcif0) != 0U);
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&DMA1_Stream0->CR) & DMA_SxCR_EN_Msk);

    /* RX 4 programmed / 8 bound confirms only first 4 bytes moved */
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_h7_dma_bind_uart(0U, 1U, 0U));
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_h7_dma_bind_mem(0U, 1U, rx_buf, sizeof(rx_buf)));
    reg_write32(&DMA1_Stream1->NDTR, 4U);
    reg_write32(&DMA1_Stream1->CR, DMA_SxCR_TRBUFF_Msk | DMA_SxCR_EN_Msk);
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_h7_dma_step(0U, 1U, 2U));
    MDRV_TEST_ASSERT_EQ_U32(2U, reg_read32(&DMA1_Stream1->NDTR));
    MDRV_TEST_ASSERT_TRUE((reg_read32(&DMA1->LISR) & htif1) != 0U);
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_h7_dma_step(0U, 1U, 2U));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&DMA1_Stream1->NDTR));
    MDRV_TEST_ASSERT_TRUE((reg_read32(&DMA1->LISR) & tcif1) != 0U);
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&DMA1_Stream1->CR) & DMA_SxCR_EN_Msk);
    MDRV_TEST_ASSERT_MEM_EQ(tx_buf, rx_buf, 4U);
    MDRV_TEST_ASSERT_MEM_EQ(guard, &rx_buf[4], 4U);

    /* Rearm stream 0 after auto-clear with 2 bytes */
    reg_write32(&DMA1->LIFCR, htif0 | tcif0);
    mdrv_shadow_h7_uart_set_loopback(0U, false);
    reg_write32(&DMA1_Stream0->NDTR, 2U);
    reg_set_bits32(&DMA1_Stream0->CR, DMA_SxCR_EN_Msk);
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_h7_dma_step(0U, 0U, 1U));
    MDRV_TEST_ASSERT_EQ_U32(1U, reg_read32(&DMA1_Stream0->NDTR));
    MDRV_TEST_ASSERT_TRUE((reg_read32(&DMA1->LISR) & htif0) != 0U);
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_h7_dma_step(0U, 0U, 1U));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&DMA1_Stream0->NDTR));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&DMA1_Stream0->CR) & DMA_SxCR_EN_Msk);

    /* Circular mode keeps EN=1 and reloads programmed NDTR=4 (not bound mem_len=8) */
    reg_write32(&DMA1->LIFCR, htif0 | tcif0);
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_h7_dma_bind_mem(0U, 0U, tx_buf, sizeof(tx_buf)));
    reg_write32(&DMA1_Stream0->NDTR, 4U);
    reg_write32(&DMA1_Stream0->CR, DMA_SxCR_TRBUFF_Msk | (1U << DMA_SxCR_DIR_Pos) |
                                        DMA_SxCR_CIRC_Msk | DMA_SxCR_EN_Msk);
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_h7_dma_step(0U, 0U, 2U));
    MDRV_TEST_ASSERT_EQ_U32(2U, reg_read32(&DMA1_Stream0->NDTR));
    MDRV_TEST_ASSERT_TRUE((reg_read32(&DMA1->LISR) & htif0) != 0U);
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_h7_dma_step(0U, 0U, 2U));
    MDRV_TEST_ASSERT_EQ_U32(4U, reg_read32(&DMA1_Stream0->NDTR));
    MDRV_TEST_ASSERT_TRUE((reg_read32(&DMA1->LISR) & tcif0) != 0U);
    MDRV_TEST_ASSERT_TRUE((reg_read32(&DMA1_Stream0->CR) & DMA_SxCR_EN_Msk) != 0U);
    reg_write32(&DMA1->LIFCR, htif0 | tcif0);
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_h7_dma_step(0U, 0U, 2U));
    MDRV_TEST_ASSERT_EQ_U32(2U, reg_read32(&DMA1_Stream0->NDTR));
    MDRV_TEST_ASSERT_TRUE((reg_read32(&DMA1->LISR) & htif0) != 0U);
    MDRV_TEST_ASSERT_EQ_SIZE(12U,
                             mdrv_shadow_uart_tx_copy(mdrv_shadow_h7_uart_ctl(0U), tx_cap, 16U));
    MDRV_TEST_ASSERT_MEM_EQ(tx_buf, &tx_cap[0], 4U);
    MDRV_TEST_ASSERT_MEM_EQ(tx_buf, &tx_cap[4], 2U);
    MDRV_TEST_ASSERT_MEM_EQ(tx_buf, &tx_cap[6], 4U);
    MDRV_TEST_ASSERT_MEM_EQ(tx_buf, &tx_cap[10], 2U);

    /* Safety bound stops at mem_len=4 when NDTR=6 */
    MDRV_TEST_ASSERT_TRUE(rcc_periph_reset_pulse(RCC_PERIPH_DMA1));
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_h7_dma_bind_uart(0U, 0U, 0U));
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_h7_dma_bind_mem(0U, 0U, tx_buf, 4U));
    reg_write32(&DMA1_Stream0->NDTR, 6U);
    reg_write32(&DMA1_Stream0->CR,
                DMA_SxCR_TRBUFF_Msk | (1U << DMA_SxCR_DIR_Pos) | DMA_SxCR_EN_Msk);
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_h7_dma_step(0U, 0U, 6U));
    MDRV_TEST_ASSERT_EQ_U32(2U, reg_read32(&DMA1_Stream0->NDTR));
    MDRV_TEST_ASSERT_TRUE((reg_read32(&DMA1_Stream0->CR) & DMA_SxCR_EN_Msk) != 0U);

    /* Delayed EN clear: repeated clear must not restart countdown; disabled CR write stays 0 */
    mdrv_shadow_h7_dma_set_en_clear_delay(0U, 0U, 2U);
    reg_clear_bits32(&DMA1_Stream0->CR, DMA_SxCR_EN_Msk);
    MDRV_TEST_ASSERT_TRUE((reg_read32(&DMA1_Stream0->CR) & DMA_SxCR_EN_Msk) != 0U);
    reg_write32(&DMA1_Stream0->CR, DMA_SxCR_TRBUFF_Msk);
    MDRV_TEST_ASSERT_TRUE((reg_read32(&DMA1_Stream0->CR) & DMA_SxCR_EN_Msk) != 0U);
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&DMA1_Stream0->CR) & DMA_SxCR_EN_Msk);

    reg_write32(&DMA1_Stream0->CR, DMA_SxCR_TRBUFF_Msk | (1U << DMA_SxCR_DIR_Pos));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&DMA1_Stream0->CR) & DMA_SxCR_EN_Msk);
    reg_write32(&DMA1_Stream0->NDTR, 5U);
    MDRV_TEST_ASSERT_EQ_U32(5U, reg_read32(&DMA1_Stream0->NDTR));
}

static void test_h7_shadow_layout_offsets_and_bounds(void) {
    uint32_t host_word = 0xCAFEBABEU;
    const uintptr_t bank = (uintptr_t)&g_mdrv_shadow_h7;
    const uintptr_t bank_end = bank + sizeof(g_mdrv_shadow_h7);

    mdrv_reg_shim_reset();
    mdrv_shadow_h7_reset();
    mdrv_shadow_h7_attach();

    /* RM0433 / vendored CMSIS: DMA2 = DMA1 + 0x400, DMAMUX1 = DMA1 + 0x800. */
    MDRV_TEST_ASSERT_EQ_U32(0x400U, (uint32_t)(DMA2_BASE - DMA1_BASE));
    MDRV_TEST_ASSERT_EQ_U32(0x800U, (uint32_t)(DMAMUX1_BASE - DMA1_BASE));
    MDRV_TEST_ASSERT_EQ_U32(0x10U, (uint32_t)(DMA1_Stream0_BASE - DMA1_BASE));
    MDRV_TEST_ASSERT_EQ_U32(0x18U, (uint32_t)(DMA1_Stream1_BASE - DMA1_Stream0_BASE));
    MDRV_TEST_ASSERT_EQ_U32(0x10U + (7U * 0x18U), (uint32_t)(DMA1_Stream7_BASE - DMA1_BASE));
    MDRV_TEST_ASSERT_EQ_U32(0x10U + (7U * 0x18U), (uint32_t)(DMA2_Stream7_BASE - DMA2_BASE));
    MDRV_TEST_ASSERT_EQ_U32(0x3CU, (uint32_t)(DMAMUX1_Channel15_BASE - DMAMUX1_BASE));
    MDRV_TEST_ASSERT_EQ_U32(0x80U, (uint32_t)(DMAMUX1_ChannelStatus_BASE - DMAMUX1_BASE));

    MDRV_TEST_ASSERT_TRUE((RCC_BASE >= bank) && (RCC_BASE + sizeof(RCC_TypeDef) <= bank_end));
    MDRV_TEST_ASSERT_TRUE((DMA1_BASE >= bank) && (DMA1_BASE + sizeof(DMA_TypeDef) <= bank_end));
    MDRV_TEST_ASSERT_TRUE((DMA2_BASE >= bank) && (DMA2_BASE + sizeof(DMA_TypeDef) <= bank_end));
    MDRV_TEST_ASSERT_TRUE((DMA2_Stream7_BASE >= bank) &&
                          (DMA2_Stream7_BASE + sizeof(DMA_Stream_TypeDef) <= bank_end));
    MDRV_TEST_ASSERT_TRUE((DMAMUX1_BASE >= bank) &&
                          (DMAMUX1_BASE + sizeof(DMAMUX_Channel_TypeDef) <= bank_end));
    MDRV_TEST_ASSERT_TRUE((DMAMUX1_ChannelStatus_BASE >= bank) &&
                          (DMAMUX1_ChannelStatus_BASE + sizeof(DMAMUX_ChannelStatus_TypeDef) <= bank_end));
    MDRV_TEST_ASSERT_TRUE((USART1_BASE >= bank) && (USART1_BASE + sizeof(USART_TypeDef) <= bank_end));
    MDRV_TEST_ASSERT_TRUE((UART4_BASE >= bank) && (UART4_BASE + sizeof(USART_TypeDef) <= bank_end));
    MDRV_TEST_ASSERT_TRUE((UART8_BASE >= bank) && (UART8_BASE + sizeof(USART_TypeDef) <= bank_end));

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
        {"h7_rcc_all_uarts_and_absent_periphs", test_h7_rcc_all_uarts_and_absent_periphs},
        {"h7_usart_v2_presc_icr_rdr_tdr_and_acks", test_h7_usart_v2_presc_icr_rdr_tdr_and_acks},
        {"h7_dmamux_trbuff_and_uart_dma_step", test_h7_dmamux_trbuff_and_uart_dma_step},
        {"h7_dma_programmed_ndtr_partial_rearm_and_circular",
         test_h7_dma_programmed_ndtr_partial_rearm_and_circular},
        {"h7_shadow_layout_offsets_and_bounds", test_h7_shadow_layout_offsets_and_bounds},
    };
    return mdrv_test_run_all(cases, sizeof(cases) / sizeof(cases[0]), "shadow_h7_c11");
}
