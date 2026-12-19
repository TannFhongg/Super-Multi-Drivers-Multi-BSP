#include "mdrv_cmsis.h"
#include "mdrv_reg_shim.h"
#include "mdrv_shadow_f1.h"
#include "mdrv_test.h"
#include "rcc_periph.h"
#include "reg.h"

#if defined(USART_CR1_OVER8)
#error "STM32F103xB must not define USART_CR1_OVER8"
#endif

static void test_f1_rcc_enable_reset_and_unclocked_tracking(void) {
    mdrv_reg_shim_reset();
    mdrv_shadow_f1_reset();
    mdrv_shadow_f1_attach();

    MDRV_TEST_ASSERT_FALSE(mdrv_shadow_f1_uart_clock_enabled(0U));
    MDRV_TEST_ASSERT_FALSE(mdrv_shadow_f1_dma1_clock_enabled());

    /* Touching USART1 before enabling clock increments unclocked_access_count */
    (void)reg_read32(&USART1->SR);
    MDRV_TEST_ASSERT_EQ_U32(1U, mdrv_shadow_f1_uart_ctl(0U)->unclocked_access_count);

    MDRV_TEST_ASSERT_TRUE(rcc_periph_enable(RCC_PERIPH_USART1));
    MDRV_TEST_ASSERT_TRUE(rcc_periph_enable(RCC_PERIPH_USART2));
    MDRV_TEST_ASSERT_TRUE(rcc_periph_enable(RCC_PERIPH_USART3));
    MDRV_TEST_ASSERT_TRUE(rcc_periph_enable(RCC_PERIPH_DMA1));
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f1_uart_clock_enabled(0U));
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f1_uart_clock_enabled(1U));
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f1_uart_clock_enabled(2U));
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f1_dma1_clock_enabled());

    /* Absent F1 peripherals and DMA1 reset bit must return false */
    MDRV_TEST_ASSERT_FALSE(rcc_periph_enable(RCC_PERIPH_DMA2));
    MDRV_TEST_ASSERT_FALSE(rcc_periph_enable(RCC_PERIPH_SPI3));
    MDRV_TEST_ASSERT_FALSE(rcc_periph_enable(RCC_PERIPH_USART6));
    MDRV_TEST_ASSERT_FALSE(rcc_periph_enable(RCC_PERIPH_FDCAN));
    MDRV_TEST_ASSERT_FALSE(rcc_periph_enable(RCC_PERIPH_COUNT));
    MDRV_TEST_ASSERT_FALSE(rcc_periph_disable(RCC_PERIPH_DMA2));
    MDRV_TEST_ASSERT_FALSE(rcc_periph_reset_pulse(RCC_PERIPH_DMA1));

    reg_write32(&USART1->BRR, 0x0271U);
    reg_write32(&USART1->CR1, USART_CR1_UE_Msk | USART_CR1_TE_Msk | USART_CR1_RE_Msk);
    MDRV_TEST_ASSERT_TRUE(rcc_periph_reset_pulse(RCC_PERIPH_USART1));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&USART1->CR1));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&USART1->BRR));
    MDRV_TEST_ASSERT_EQ_U32(USART_SR_TXE_Msk | USART_SR_TC_Msk, reg_read32(&USART1->SR));

    MDRV_TEST_ASSERT_TRUE(rcc_periph_disable(RCC_PERIPH_USART1));
    MDRV_TEST_ASSERT_FALSE(mdrv_shadow_f1_uart_clock_enabled(0U));
}

static void test_f1_uart_sr_dr_sequence_tc_and_faults(void) {
    mdrv_reg_shim_reset();
    mdrv_shadow_f1_reset();
    mdrv_shadow_f1_attach();

    MDRV_TEST_ASSERT_TRUE(rcc_periph_enable(RCC_PERIPH_USART1));
    reg_write32(&USART1->BRR, 0x0271U);
    reg_write32(&USART1->CR1, USART_CR1_UE_Msk | USART_CR1_TE_Msk | USART_CR1_RE_Msk);

    /* Writing BRR while UE=1 is rejected and recorded */
    reg_write32(&USART1->BRR, 0x0139U);
    MDRV_TEST_ASSERT_EQ_U32(0x0271U, reg_read32(&USART1->BRR));
    MDRV_TEST_ASSERT_EQ_U32(1U, mdrv_shadow_f1_uart_ctl(0U)->brr_write_while_enabled_count);

    /* Inject RX byte with FE, plus ORE and IDLE flags */
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f1_uart_inject_rx(0U, 0x5AU, MDRV_SHADOW_ERR_FE));
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f1_uart_inject_ore(0U));
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f1_uart_inject_idle(0U));

    /* Reading DR without reading SR first must NOT clear ORE/IDLE */
    MDRV_TEST_ASSERT_EQ_U32(0x5AU, reg_read32(&USART1->DR));
    uint32_t sr = reg_read32(&USART1->SR);
    MDRV_TEST_ASSERT_TRUE((sr & USART_SR_ORE_Msk) != 0U);
    MDRV_TEST_ASSERT_TRUE((sr & USART_SR_IDLE_Msk) != 0U);

    /* Authentic RM0008 SR -> DR read sequence clears ORE/IDLE/PE/FE/NE */
    (void)reg_read32(&USART1->DR);
    sr = reg_read32(&USART1->SR);
    MDRV_TEST_ASSERT_EQ_U32(0U, sr & (USART_SR_ORE_Msk | USART_SR_IDLE_Msk | USART_SR_FE_Msk));

    /* SR.TC is rc_w0: writing 1 keeps TC set, writing 0 clears TC */
    reg_write32(&USART1->SR, USART_SR_TC_Msk);
    MDRV_TEST_ASSERT_TRUE((reg_read32(&USART1->SR) & USART_SR_TC_Msk) != 0U);
    reg_write32(&USART1->SR, ~USART_SR_TC_Msk);
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&USART1->SR) & USART_SR_TC_Msk);
}

static void test_f1_uart_loopback_and_tx_stall_timeout(void) {
    uint8_t tx_cap[4] = {0U};
    mdrv_reg_shim_reset();
    mdrv_shadow_f1_reset();
    mdrv_shadow_f1_attach();

    MDRV_TEST_ASSERT_TRUE(rcc_periph_enable(RCC_PERIPH_USART2));
    mdrv_shadow_f1_uart_set_loopback(1U, true);
    mdrv_shadow_f1_uart_set_tx_stall(1U, 3U);
    reg_write32(&USART2->CR1, USART_CR1_UE_Msk | USART_CR1_TE_Msk | USART_CR1_RE_Msk);

    reg_write32(&USART2->DR, 0x41U);
    MDRV_TEST_ASSERT_EQ_SIZE(1U, mdrv_shadow_uart_tx_copy(mdrv_shadow_f1_uart_ctl(1U), tx_cap, 4U));
    MDRV_TEST_ASSERT_EQ_U32(0x41U, (uint32_t)tx_cap[0]);

    /* Timeout expires while TXE remains stalled */
    mdrv_test_tick_reset(UINT32_MAX - 1U);
    mdrv_test_tick_set_auto_step_ms(2U);
    MDRV_TEST_ASSERT_EQ_U32(
        0U, (uint32_t)reg_wait_bits32(&USART2->SR, USART_SR_TXE_Msk, USART_SR_TXE_Msk, 2U,
                                      mdrv_test_tick_poll_ms));

    /* Subsequent poll finishes the stall and sees TXE + looped RXNE byte */
    MDRV_TEST_ASSERT_EQ_U32(
        1U, (uint32_t)reg_wait_bits32(&USART2->SR, USART_SR_TXE_Msk, USART_SR_TXE_Msk, 5U,
                                      mdrv_test_tick_poll_ms));
    MDRV_TEST_ASSERT_TRUE((reg_read32(&USART2->SR) & USART_SR_RXNE_Msk) != 0U);
    MDRV_TEST_ASSERT_EQ_U32(0x41U, reg_read32(&USART2->DR));
}

static void test_f1_dma_ifcr_en_delay_step_and_erratum(void) {
    static const uint8_t src[6] = {1U, 2U, 3U, 4U, 5U, 6U};
    uint8_t dst[6] = {0U};
    uint8_t tx_buf[4] = {0x10U, 0x20U, 0x30U, 0x40U};
    uint8_t rx_buf[4] = {0U};

    mdrv_reg_shim_reset();
    mdrv_shadow_f1_reset();
    mdrv_shadow_f1_attach();

    MDRV_TEST_ASSERT_TRUE(rcc_periph_enable(RCC_PERIPH_DMA1));
    MDRV_TEST_ASSERT_TRUE(rcc_periph_enable(RCC_PERIPH_USART1));

    /* Channel 1 MEM2MEM half + full transfer flags */
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f1_dma_bind_mem2mem(0U, src, dst, sizeof(src)));
    reg_write32(&DMA1_Channel1->CNDTR, (uint32_t)sizeof(src));
    reg_write32(&DMA1_Channel1->CCR, DMA_CCR_MEM2MEM_Msk | DMA_CCR_MINC_Msk | DMA_CCR_EN_Msk);
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f1_dma_step(0U, 3U));
    MDRV_TEST_ASSERT_TRUE((reg_read32(&DMA1->ISR) & DMA_ISR_HTIF1_Msk) != 0U);
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&DMA1->ISR) & DMA_ISR_TCIF1_Msk);
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f1_dma_step(0U, 3U));
    MDRV_TEST_ASSERT_TRUE((reg_read32(&DMA1->ISR) & DMA_ISR_TCIF1_Msk) != 0U);
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&DMA1_Channel1->CNDTR));
    /* RM0008 §13.4.3: on F1, CCR.EN stays 1 after normal completion until SW clears it. */
    MDRV_TEST_ASSERT_TRUE((reg_read32(&DMA1_Channel1->CCR) & DMA_CCR_EN_Msk) != 0U);
    MDRV_TEST_ASSERT_FALSE(mdrv_shadow_f1_dma_step(0U, 1U));
    MDRV_TEST_ASSERT_MEM_EQ(src, dst, sizeof(src));

    /* RM0008 §13.4.4: CNDTR is read-only while EN=1. */
    reg_write32(&DMA1_Channel1->CNDTR, 4U);
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&DMA1_Channel1->CNDTR));

    /* Clearing CGIF1 while EN=1 triggers ES096 §2.4.1 counter and clears flags */
    reg_write32(&DMA1->IFCR, DMA_IFCR_CGIF1_Msk);
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&DMA1->IFCR));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&DMA1->ISR) & 0xFUL);
    MDRV_TEST_ASSERT_EQ_U32(1U, mdrv_shadow_f1_cgif_while_active_count(0U));

    /* Delayed EN clear on channel 1: repeated clear must not restart countdown */
    mdrv_shadow_f1_dma_set_en_clear_delay(0U, 2U);
    reg_clear_bits32(&DMA1_Channel1->CCR, DMA_CCR_EN_Msk);
    MDRV_TEST_ASSERT_TRUE((reg_read32(&DMA1_Channel1->CCR) & DMA_CCR_EN_Msk) != 0U);
    reg_write32(&DMA1_Channel1->CCR, DMA_CCR_MINC_Msk);
    MDRV_TEST_ASSERT_TRUE((reg_read32(&DMA1_Channel1->CCR) & DMA_CCR_EN_Msk) != 0U);
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&DMA1_Channel1->CCR) & DMA_CCR_EN_Msk);

    /* Reconfiguring CCR with EN=0 while disabled must keep EN=0 and allow CNDTR write */
    reg_write32(&DMA1_Channel1->CCR, DMA_CCR_MEM2MEM_Msk | DMA_CCR_MINC_Msk);
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&DMA1_Channel1->CCR) & DMA_CCR_EN_Msk);
    reg_write32(&DMA1_Channel1->CNDTR, 5U);
    MDRV_TEST_ASSERT_EQ_U32(5U, reg_read32(&DMA1_Channel1->CNDTR));

    /* USART1 TX (ch4 -> idx 3) loopback to RX (ch5 -> idx 4) + error injection */
    mdrv_shadow_f1_uart_set_loopback(0U, true);
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f1_dma_bind_uart(3U, 0U));
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f1_dma_bind_mem(3U, tx_buf, sizeof(tx_buf)));
    reg_write32(&DMA1_Channel4->CNDTR, (uint32_t)sizeof(tx_buf));
    reg_write32(&DMA1_Channel4->CCR, DMA_CCR_DIR_Msk | DMA_CCR_MINC_Msk | DMA_CCR_EN_Msk);
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f1_dma_step(3U, sizeof(tx_buf)));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&DMA1_Channel4->CNDTR));
    MDRV_TEST_ASSERT_TRUE((reg_read32(&DMA1_Channel4->CCR) & DMA_CCR_EN_Msk) != 0U);

    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f1_dma_bind_uart(4U, 0U));
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f1_dma_bind_mem(4U, rx_buf, sizeof(rx_buf)));
    reg_write32(&DMA1_Channel5->CNDTR, (uint32_t)sizeof(rx_buf));
    reg_write32(&DMA1_Channel5->CCR, DMA_CCR_MINC_Msk | DMA_CCR_EN_Msk);
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f1_dma_step(4U, sizeof(rx_buf)));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&DMA1_Channel5->CNDTR));
    MDRV_TEST_ASSERT_TRUE((reg_read32(&DMA1_Channel5->CCR) & DMA_CCR_EN_Msk) != 0U);
    MDRV_TEST_ASSERT_MEM_EQ(tx_buf, rx_buf, sizeof(tx_buf));

    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f1_dma_inject_error(4U));
    MDRV_TEST_ASSERT_TRUE((reg_read32(&DMA1->ISR) & (1U << DMA_ISR_TEIF5_Pos)) != 0U);
    reg_write32(&DMA1->IFCR, (1U << DMA_ISR_TEIF5_Pos));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&DMA1->ISR) & (1U << DMA_ISR_TEIF5_Pos));
}

static void test_f1_dma_programmed_cndtr_partial_rearm_and_circular(void) {
    static const uint8_t src[8] = {1U, 2U, 3U, 4U, 0xE1U, 0xE2U, 0xE3U, 0xE4U};
    static const uint8_t guard[4] = {0xEEU, 0xEEU, 0xEEU, 0xEEU};
    uint8_t dst[8] = {0xEEU, 0xEEU, 0xEEU, 0xEEU, 0xEEU, 0xEEU, 0xEEU, 0xEEU};
    uint8_t tx_buf[8] = {0x11U, 0x22U, 0x33U, 0x44U, 0x99U, 0x88U, 0x77U, 0x66U};
    uint8_t tx_cap[8] = {0U};

    mdrv_reg_shim_reset();
    mdrv_shadow_f1_reset();
    mdrv_shadow_f1_attach();
    MDRV_TEST_ASSERT_TRUE(rcc_periph_enable(RCC_PERIPH_DMA1));
    MDRV_TEST_ASSERT_TRUE(rcc_periph_enable(RCC_PERIPH_USART1));

    /* 4 programmed bytes over an 8-byte bound buffer with split 1-byte steps */
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f1_dma_bind_mem2mem(0U, src, dst, sizeof(dst)));
    reg_write32(&DMA1_Channel1->CNDTR, 4U);
    reg_write32(&DMA1_Channel1->CCR, DMA_CCR_MEM2MEM_Msk | DMA_CCR_MINC_Msk | DMA_CCR_EN_Msk);
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f1_dma_step(0U, 1U));
    MDRV_TEST_ASSERT_EQ_U32(3U, reg_read32(&DMA1_Channel1->CNDTR));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&DMA1->ISR) & (DMA_ISR_HTIF1_Msk | DMA_ISR_TCIF1_Msk));
    reg_write32(&DMA1_Channel1->CNDTR, 8U);
    MDRV_TEST_ASSERT_EQ_U32(3U, reg_read32(&DMA1_Channel1->CNDTR));

    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f1_dma_step(0U, 1U));
    MDRV_TEST_ASSERT_EQ_U32(2U, reg_read32(&DMA1_Channel1->CNDTR));
    MDRV_TEST_ASSERT_TRUE((reg_read32(&DMA1->ISR) & DMA_ISR_HTIF1_Msk) != 0U);
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&DMA1->ISR) & DMA_ISR_TCIF1_Msk);

    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f1_dma_step(0U, 1U));
    MDRV_TEST_ASSERT_EQ_U32(1U, reg_read32(&DMA1_Channel1->CNDTR));
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f1_dma_step(0U, 1U));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&DMA1_Channel1->CNDTR));
    MDRV_TEST_ASSERT_TRUE((reg_read32(&DMA1->ISR) & DMA_ISR_TCIF1_Msk) != 0U);
    MDRV_TEST_ASSERT_TRUE((reg_read32(&DMA1_Channel1->CCR) & DMA_CCR_EN_Msk) != 0U);
    MDRV_TEST_ASSERT_MEM_EQ(src, dst, 4U);
    MDRV_TEST_ASSERT_MEM_EQ(guard, &dst[4], 4U);

    /* Software must clear EN before reprogramming CNDTR to rearm with 3 bytes */
    reg_clear_bits32(&DMA1_Channel1->CCR, DMA_CCR_EN_Msk);
    reg_write32(&DMA1->IFCR, DMA_IFCR_CGIF1_Msk);
    dst[0] = 0U;
    dst[1] = 0U;
    dst[2] = 0U;
    dst[3] = 0xEEU;
    reg_write32(&DMA1_Channel1->CNDTR, 3U);
    reg_set_bits32(&DMA1_Channel1->CCR, DMA_CCR_EN_Msk);
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f1_dma_step(0U, 2U));
    MDRV_TEST_ASSERT_EQ_U32(1U, reg_read32(&DMA1_Channel1->CNDTR));
    MDRV_TEST_ASSERT_TRUE((reg_read32(&DMA1->ISR) & DMA_ISR_HTIF1_Msk) != 0U);
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f1_dma_step(0U, 1U));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&DMA1_Channel1->CNDTR));
    MDRV_TEST_ASSERT_TRUE((reg_read32(&DMA1->ISR) & DMA_ISR_TCIF1_Msk) != 0U);
    MDRV_TEST_ASSERT_MEM_EQ(src, dst, 3U);
    MDRV_TEST_ASSERT_EQ_U32(0xEEU, (uint32_t)dst[3]);

    const uint32_t htif4 = 1U << DMA_ISR_HTIF4_Pos;
    const uint32_t tcif4 = 1U << DMA_ISR_TCIF4_Pos;
    const uint32_t cgif4 = DMA_IFCR_CGIF1_Msk << (3U * 4U);

    /* Circular mode reloads programmed CNDTR=4 (not bound mem_len=8) */
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f1_dma_bind_uart(3U, 0U));
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f1_dma_bind_mem(3U, tx_buf, sizeof(tx_buf)));
    reg_write32(&DMA1_Channel4->CNDTR, 4U);
    reg_write32(&DMA1_Channel4->CCR,
                DMA_CCR_DIR_Msk | DMA_CCR_MINC_Msk | DMA_CCR_CIRC_Msk | DMA_CCR_EN_Msk);
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f1_dma_step(3U, 2U));
    MDRV_TEST_ASSERT_EQ_U32(2U, reg_read32(&DMA1_Channel4->CNDTR));
    MDRV_TEST_ASSERT_TRUE((reg_read32(&DMA1->ISR) & htif4) != 0U);
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f1_dma_step(3U, 2U));
    MDRV_TEST_ASSERT_EQ_U32(4U, reg_read32(&DMA1_Channel4->CNDTR));
    MDRV_TEST_ASSERT_TRUE((reg_read32(&DMA1->ISR) & tcif4) != 0U);
    MDRV_TEST_ASSERT_TRUE((reg_read32(&DMA1_Channel4->CCR) & DMA_CCR_EN_Msk) != 0U);
    reg_write32(&DMA1->IFCR, cgif4);
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f1_dma_step(3U, 2U));
    MDRV_TEST_ASSERT_EQ_U32(2U, reg_read32(&DMA1_Channel4->CNDTR));
    MDRV_TEST_ASSERT_TRUE((reg_read32(&DMA1->ISR) & htif4) != 0U);
    MDRV_TEST_ASSERT_EQ_SIZE(6U, mdrv_shadow_uart_tx_copy(mdrv_shadow_f1_uart_ctl(0U), tx_cap, 8U));
    MDRV_TEST_ASSERT_MEM_EQ(tx_buf, tx_cap, 4U);
    MDRV_TEST_ASSERT_MEM_EQ(tx_buf, &tx_cap[4], 2U);

    /* Safety bound prevents reading past mem_len when CNDTR > mem_len */
    reg_clear_bits32(&DMA1_Channel1->CCR, DMA_CCR_EN_Msk);
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f1_dma_bind_mem2mem(0U, src, dst, 4U));
    reg_write32(&DMA1_Channel1->CNDTR, 6U);
    reg_set_bits32(&DMA1_Channel1->CCR, DMA_CCR_EN_Msk);
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_f1_dma_step(0U, 6U));
    MDRV_TEST_ASSERT_EQ_U32(2U, reg_read32(&DMA1_Channel1->CNDTR));
}

static void test_f1_shadow_layout_offsets_and_bounds(void) {
    uint32_t host_word = 0xCAFEBABEU;
    const uintptr_t bank = (uintptr_t)&g_mdrv_shadow_f1;
    const uintptr_t bank_end = bank + sizeof(g_mdrv_shadow_f1);

    mdrv_reg_shim_reset();
    mdrv_shadow_f1_reset();
    mdrv_shadow_f1_attach();

    /* RM0008 Table 81 / vendored CMSIS: channel blocks at +0x08, stride 0x14. */
    MDRV_TEST_ASSERT_EQ_U32(0x08U, (uint32_t)(DMA1_Channel1_BASE - DMA1_BASE));
    MDRV_TEST_ASSERT_EQ_U32(0x14U, (uint32_t)(DMA1_Channel2_BASE - DMA1_Channel1_BASE));
    MDRV_TEST_ASSERT_EQ_U32(0x80U, (uint32_t)(DMA1_Channel7_BASE - DMA1_BASE));
    MDRV_TEST_ASSERT_EQ_U32(0x14U, (uint32_t)(DMA1_Channel7_BASE - DMA1_Channel6_BASE));

    /* Every peripheral base must resolve inside the shadow bank (host safety). */
    MDRV_TEST_ASSERT_TRUE((RCC_BASE >= bank) && (RCC_BASE + sizeof(RCC_TypeDef) <= bank_end));
    MDRV_TEST_ASSERT_TRUE((DMA1_BASE >= bank) && (DMA1_BASE + sizeof(DMA_TypeDef) <= bank_end));
    MDRV_TEST_ASSERT_TRUE((DMA1_Channel1_BASE >= bank) &&
                          (DMA1_Channel1_BASE + sizeof(DMA_Channel_TypeDef) <= bank_end));
    MDRV_TEST_ASSERT_TRUE((DMA1_Channel7_BASE >= bank) &&
                          (DMA1_Channel7_BASE + sizeof(DMA_Channel_TypeDef) <= bank_end));
    MDRV_TEST_ASSERT_TRUE((USART1_BASE >= bank) && (USART1_BASE + sizeof(USART_TypeDef) <= bank_end));
    MDRV_TEST_ASSERT_TRUE((USART2_BASE >= bank) && (USART2_BASE + sizeof(USART_TypeDef) <= bank_end));
    MDRV_TEST_ASSERT_TRUE((USART3_BASE >= bank) && (USART3_BASE + sizeof(USART_TypeDef) <= bank_end));

    /* Out-of-bank register accesses are refused without touching host memory. */
    reg_write32(&host_word, 0x12345678U);
    MDRV_TEST_ASSERT_EQ_U32(0xCAFEBABEU, host_word);
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&host_word));
    reg_rmw32(&host_word, 0U, 0xFFFFFFFFU);
    MDRV_TEST_ASSERT_EQ_U32(0xCAFEBABEU, host_word);
    MDRV_TEST_ASSERT_EQ_SIZE(3U, mdrv_reg_shim_oob_count());
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_reg_shim_log_count());
    MDRV_TEST_ASSERT_EQ_U32(0U, mdrv_shadow_f1_uart_ctl(0U)->unclocked_access_count);
}

int main(void) {
    const mdrv_test_case_t cases[] = {
        {"f1_rcc_enable_reset_and_unclocked_tracking",
         test_f1_rcc_enable_reset_and_unclocked_tracking},
        {"f1_uart_sr_dr_sequence_tc_and_faults", test_f1_uart_sr_dr_sequence_tc_and_faults},
        {"f1_uart_loopback_and_tx_stall_timeout", test_f1_uart_loopback_and_tx_stall_timeout},
        {"f1_dma_ifcr_en_delay_step_and_erratum", test_f1_dma_ifcr_en_delay_step_and_erratum},
        {"f1_dma_programmed_cndtr_partial_rearm_and_circular",
         test_f1_dma_programmed_cndtr_partial_rearm_and_circular},
        {"f1_shadow_layout_offsets_and_bounds", test_f1_shadow_layout_offsets_and_bounds},
    };
    return mdrv_test_run_all(cases, sizeof(cases) / sizeof(cases[0]), "shadow_f1_c11");
}
