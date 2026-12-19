#include "fake_uart_port.h"
#include "mdrv_host_hooks.h"
#include "mdrv_test.h"

static mdrv_uart_port_state_t g_uart_ps;
static mdrv_test_cb_rec_t g_uart_cb;

/* Test-local portable IRQ entrypoint (supplied by src/uart/uart.c in integrated builds). */
void mdrv_uart_irq_handler(mdrv_uart_id_t id) {
    uint32_t st = mdrv_uart_port_status(&g_uart_ps);
    (void)id;
    mdrv_test_cb_record(&g_uart_cb, (int32_t)MDRV_EVENT_COMPLETE, (int32_t)st, &g_uart_ps);
}

static void test_fake_uart_ids_formats_and_clocks(void) {
    mdrv_uart_config_t cfg = MDRV_UART_CONFIG_DEFAULT;
    mdrv_uart_baud_t baud = {0U, 0x0271U, 115200U};
    mdrv_uart_port_state_t ps = {{0U}};

    mdrv_fake_uart_reset();
    mdrv_uart_port_deinit(&ps); /* Safe no-op on uninitialized handle */

    MDRV_TEST_ASSERT_TRUE(mdrv_uart_port_id_valid(MDRV_UART1));
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_port_id_valid(MDRV_UART2));
#if defined(MDRV_FAMILY_F1)
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_port_id_valid(MDRV_UART3));
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_port_id_valid((mdrv_uart_id_t)6));
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_port_format_supported(MDRV_UART_FMT_7N1));
#elif defined(MDRV_FAMILY_F4)
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_port_id_valid(MDRV_UART6));
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_port_id_valid((mdrv_uart_id_t)3));
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_port_format_supported(MDRV_UART_FMT_7N1));
#else
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_port_id_valid(MDRV_UART8));
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_port_id_valid((mdrv_uart_id_t)9));
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_port_format_supported(MDRV_UART_FMT_7N1));
#endif

    /* 9-bit formats cannot be represented by byte API -> unsupported on all families */
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_port_format_supported(MDRV_UART_FMT_9N1));
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_port_format_supported(MDRV_UART_FMT_9E1));
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_port_format_supported(MDRV_UART_FMT_9O1));

    cfg.format = MDRV_UART_FMT_9N1;
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_UNSUPPORTED,
                            mdrv_uart_port_init(&ps, MDRV_UART1, &cfg, &baud));

    cfg.format = MDRV_UART_FMT_8N1;
#if defined(MDRV_FAMILY_F1)
    MDRV_TEST_ASSERT_EQ_U32(72000000U, mdrv_uart_port_clock_hz(MDRV_UART1));
    MDRV_TEST_ASSERT_EQ_U32(36000000U, mdrv_uart_port_clock_hz(MDRV_UART2));
    MDRV_TEST_ASSERT_EQ_U32(36000000U, mdrv_uart_port_clock_hz(MDRV_UART3));
#elif defined(MDRV_FAMILY_F4)
    MDRV_TEST_ASSERT_EQ_U32(100000000U, mdrv_uart_port_clock_hz(MDRV_UART1));
    MDRV_TEST_ASSERT_EQ_U32(50000000U, mdrv_uart_port_clock_hz(MDRV_UART2));
    MDRV_TEST_ASSERT_EQ_U32(100000000U, mdrv_uart_port_clock_hz(MDRV_UART6));
#else
    MDRV_TEST_ASSERT_EQ_U32(120000000U, mdrv_uart_port_clock_hz(MDRV_UART1));
    MDRV_TEST_ASSERT_EQ_U32(120000000U, mdrv_uart_port_clock_hz(MDRV_UART4));
    MDRV_TEST_ASSERT_EQ_U32(120000000U, mdrv_uart_port_clock_hz(MDRV_UART8));
#endif
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_set_clock_hz(MDRV_UART1, 50000000U));
    MDRV_TEST_ASSERT_EQ_U32(50000000U, mdrv_uart_port_clock_hz(MDRV_UART1));

    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_push_init_status(MDRV_ERR_BUSY));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_BUSY, mdrv_uart_port_init(&ps, MDRV_UART1, &cfg, &baud));

    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_port_init(&ps, MDRV_UART1, &cfg, &baud));
#if defined(MDRV_FAMILY_H7)
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_port_dma_addr(&ps, MDRV_DIR_TX) !=
                          mdrv_uart_port_dma_addr(&ps, MDRV_DIR_RX));
#else
    MDRV_TEST_ASSERT_EQ_U32(mdrv_uart_port_dma_addr(&ps, MDRV_DIR_TX),
                            mdrv_uart_port_dma_addr(&ps, MDRV_DIR_RX));
#endif
    mdrv_uart_port_deinit(&ps);
}

static void test_fake_uart_loopback_errors_irq_and_stall(void) {
    static uint8_t tx_cap[8];
    static mdrv_fake_uart_stats_t st;
    mdrv_uart_config_t cfg = MDRV_UART_CONFIG_DEFAULT;
    mdrv_uart_baud_t baud = {0U, 0x0271U, 115200U};

    mdrv_fake_uart_reset();
    mdrv_host_hooks_reset();
    mdrv_test_tick_reset(0U);
    mdrv_test_cb_reset(&g_uart_cb);

    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_port_init(&g_uart_ps, MDRV_UART1, &cfg, &baud));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_set_loopback(MDRV_UART1, true));
    mdrv_uart_port_tx_put(&g_uart_ps, 0x5AU);
    MDRV_TEST_ASSERT_EQ_SIZE(1U, mdrv_fake_uart_tx_copy(MDRV_UART1, tx_cap, sizeof(tx_cap)));
    MDRV_TEST_ASSERT_EQ_U32(0x5AU, (uint32_t)tx_cap[0]);
    MDRV_TEST_ASSERT_TRUE((mdrv_uart_port_status(&g_uart_ps) & MDRV_UART_PSTAT_RXNE) != 0U);
    MDRV_TEST_ASSERT_EQ_U32(0x5AU, mdrv_uart_port_rx_get(&g_uart_ps));

    /* v1 clears errors on SR->DR; v2 persists until clear_flags() (ICR W1C) */
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_inject_rx(MDRV_UART1, 0xA5U, MDRV_UART_PSTAT_FE));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_inject_flags(MDRV_UART1, MDRV_UART_PSTAT_ORE));
    MDRV_TEST_ASSERT_TRUE((mdrv_uart_port_status(&g_uart_ps) & MDRV_UART_PSTAT_FE) != 0U);
    MDRV_TEST_ASSERT_EQ_U32(0xA5U, mdrv_uart_port_rx_get(&g_uart_ps));
#if defined(MDRV_FAMILY_H7)
    MDRV_TEST_ASSERT_TRUE((mdrv_uart_port_status(&g_uart_ps) &
                           (MDRV_UART_PSTAT_FE | MDRV_UART_PSTAT_ORE)) ==
                          (MDRV_UART_PSTAT_FE | MDRV_UART_PSTAT_ORE));
    mdrv_uart_port_clear_flags(&g_uart_ps, MDRV_UART_PSTAT_FE);
    MDRV_TEST_ASSERT_EQ_U32(0U, mdrv_uart_port_status(&g_uart_ps) & MDRV_UART_PSTAT_FE);
    MDRV_TEST_ASSERT_TRUE((mdrv_uart_port_status(&g_uart_ps) & MDRV_UART_PSTAT_ORE) != 0U);
    mdrv_uart_port_clear_flags(&g_uart_ps, MDRV_UART_PSTAT_ORE);
#else
    MDRV_TEST_ASSERT_EQ_U32(
        0U, mdrv_uart_port_status(&g_uart_ps) & (MDRV_UART_PSTAT_FE | MDRV_UART_PSTAT_ORE));
#endif

    /* Spurious IRQ vs scripted wait IRQ */
    mdrv_uart_port_tx_irq_set(&g_uart_ps, false, false);
    mdrv_uart_port_rx_irq_set(&g_uart_ps, false, false);
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_trigger_irq(MDRV_UART1));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_uart_cb.count);
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_get_stats(MDRV_UART1, &st));
    MDRV_TEST_ASSERT_EQ_U32(1U, st.spurious_irq_count);

    mdrv_uart_port_rx_irq_set(&g_uart_ps, true, true);
    mdrv_uart_port_dma_set(&g_uart_ps, true, false);
    MDRV_TEST_ASSERT_TRUE(
        mdrv_fake_uart_script_wait_irq(MDRV_UART1, 1U, 2U, MDRV_UART_PSTAT_IDLE));
    mdrv_uart_port_wait_poll(&g_uart_ps);
    MDRV_TEST_ASSERT_EQ_U32(1U, g_uart_cb.count);
    mdrv_uart_port_wait_poll(&g_uart_ps);
    MDRV_TEST_ASSERT_EQ_U32(2U, g_uart_cb.count);
    MDRV_TEST_ASSERT_TRUE(g_uart_cb.last_in_isr);
    MDRV_TEST_ASSERT_EQ_U32(4U, mdrv_test_tick_get_ms());
    MDRV_TEST_ASSERT_TRUE(((uint32_t)g_uart_cb.last_status & MDRV_UART_PSTAT_IDLE) != 0U);

    /* TX stall polls keep TXE and TC cleared, then raise both TXE and TC deterministically */
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_set_tx_stall_polls(MDRV_UART1, 2U));
    mdrv_uart_port_tx_put(&g_uart_ps, 0x33U);
    uint32_t st_stall = mdrv_uart_port_status(&g_uart_ps);
    MDRV_TEST_ASSERT_EQ_U32(0U, st_stall & (MDRV_UART_PSTAT_TXE | MDRV_UART_PSTAT_TC));
    uint32_t st_done = mdrv_uart_port_status(&g_uart_ps);
    MDRV_TEST_ASSERT_TRUE((st_done & MDRV_UART_PSTAT_TXE) != 0U);
    MDRV_TEST_ASSERT_TRUE((st_done & MDRV_UART_PSTAT_TC) != 0U);

    /* Explicit TC clear stays sticky across status polls until next TX completes */
    mdrv_uart_port_clear_flags(&g_uart_ps, MDRV_UART_PSTAT_TC);
    for (uint32_t i = 0U; i < 3U; i++) {
        uint32_t st_chk = mdrv_uart_port_status(&g_uart_ps);
        MDRV_TEST_ASSERT_TRUE((st_chk & MDRV_UART_PSTAT_TXE) != 0U);
        MDRV_TEST_ASSERT_EQ_U32(0U, st_chk & MDRV_UART_PSTAT_TC);
    }

    /* New stalled TX clears sticky TC suppression once its completion arrives */
    mdrv_uart_port_tx_put(&g_uart_ps, 0x44U);
    MDRV_TEST_ASSERT_EQ_U32(
        0U, mdrv_uart_port_status(&g_uart_ps) & (MDRV_UART_PSTAT_TXE | MDRV_UART_PSTAT_TC));
    mdrv_uart_port_clear_flags(&g_uart_ps, MDRV_UART_PSTAT_TC);
    MDRV_TEST_ASSERT_TRUE((mdrv_uart_port_status(&g_uart_ps) & MDRV_UART_PSTAT_TC) != 0U);

    /* Instant TX completion also restores TC after sticky clear */
    mdrv_uart_port_clear_flags(&g_uart_ps, MDRV_UART_PSTAT_TC);
    MDRV_TEST_ASSERT_EQ_U32(0U, mdrv_uart_port_status(&g_uart_ps) & MDRV_UART_PSTAT_TC);
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_set_tx_stall_polls(MDRV_UART1, 0U));
    mdrv_uart_port_tx_put(&g_uart_ps, 0x55U);
    MDRV_TEST_ASSERT_TRUE((mdrv_uart_port_status(&g_uart_ps) & MDRV_UART_PSTAT_TC) != 0U);

    mdrv_host_hooks_reset();
    mdrv_uart_port_irq_enable(&g_uart_ps, false);
    MDRV_TEST_ASSERT_EQ_U32(1U, mdrv_host_hooks_op_count(MDRV_HOST_HOOK_NVIC_DISABLE_IRQ));
    MDRV_TEST_ASSERT_EQ_U32(1U, mdrv_host_hooks_op_count(MDRV_HOST_HOOK_NVIC_CLEAR_PENDING));
    mdrv_fake_uart_tx_clear(MDRV_UART1);
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_get_stats(MDRV_UART1, &st));
    MDRV_TEST_ASSERT_EQ_SIZE(0U, st.tx_count);
    MDRV_TEST_ASSERT_TRUE(st.tx_dma);
    MDRV_TEST_ASSERT_FALSE(st.irq_enabled);
}

int main(void) {
    const mdrv_test_case_t cases[] = {
        {"fake_uart_ids_formats_and_clocks", test_fake_uart_ids_formats_and_clocks},
        {"fake_uart_loopback_errors_irq_and_stall", test_fake_uart_loopback_errors_irq_and_stall},
    };
    return mdrv_test_run_all(cases, sizeof(cases) / sizeof(cases[0]), "fake_uart_port_c11");
}
