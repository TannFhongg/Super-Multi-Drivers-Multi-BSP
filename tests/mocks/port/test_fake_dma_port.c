#include "fake_dma_port.h"
#include "mdrv_host_hooks.h"
#include "mdrv_test.h"

static mdrv_dma_port_state_t g_irq_ps;
static mdrv_test_cb_rec_t g_irq_cb;

/* Test-local portable IRQ entrypoint (supplied by src/dma/dma.c in integrated builds). */
void mdrv_dma_irq_handler(mdrv_dma_ctrl_t ctrl, uint8_t channel) {
    mdrv_status_t st = MDRV_ERR_COUNT;
    (void)ctrl;
    (void)channel;
    bool terminal = mdrv_dma_port_irq_ack(&g_irq_ps, &st);
    if (terminal) {
        mdrv_test_cb_record(&g_irq_cb,
                            (st == MDRV_OK) ? (int32_t)MDRV_EVENT_COMPLETE
                                            : (int32_t)MDRV_EVENT_ERROR,
                            (int32_t)st, &g_irq_ps);
    }
}

static mdrv_dma_config_t make_valid_cfg(bool circular) {
    mdrv_dma_config_t cfg = MDRV_DMA_CONFIG_DEFAULT;
#if defined(MDRV_FAMILY_F1)
    cfg.ctrl = MDRV_DMA1;
    cfg.channel = 4U;
    cfg.request = 0U;
#elif defined(MDRV_FAMILY_F4)
    cfg.ctrl = MDRV_DMA2;
    cfg.channel = 7U;
    cfg.request = 4U;
#else
    cfg.ctrl = MDRV_DMA1;
    cfg.channel = 0U;
    cfg.request = 42U;
#endif
    cfg.circular = circular;
    return cfg;
}

static void test_fake_dma_validate_init_and_map(void) {
    mdrv_dma_port_state_t ps = {{0U}};
    mdrv_dma_config_t cfg = make_valid_cfg(false);
    mdrv_dma_route_t route = {MDRV_DMA1, 0U, 0U};

    mdrv_fake_dma_reset();
    mdrv_host_hooks_reset();
    mdrv_dma_port_deinit(&ps); /* Safe no-op on uninitialized handle */

    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_dma_port_validate(NULL));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_validate(&cfg));

#if defined(MDRV_FAMILY_F1)
    cfg.channel = 0U;
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_dma_port_validate(&cfg));
    cfg.channel = 8U;
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_dma_port_validate(&cfg));
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_port_map_uart(MDRV_UART1, MDRV_DIR_TX, &route));
    MDRV_TEST_ASSERT_EQ_U32(4U, (uint32_t)route.channel);
#elif defined(MDRV_FAMILY_F4)
    cfg.request = 8U;
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_dma_port_validate(&cfg));
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_port_map_uart(MDRV_UART1, MDRV_DIR_TX, &route));
    MDRV_TEST_ASSERT_EQ_U32((uint32_t)MDRV_DMA2, (uint32_t)route.ctrl);
    MDRV_TEST_ASSERT_EQ_U32(7U, (uint32_t)route.channel);
    MDRV_TEST_ASSERT_EQ_U32(4U, (uint32_t)route.request);
#else
    cfg.request = 116U;
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_dma_port_validate(&cfg));
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_port_map_uart(MDRV_UART1, MDRV_DIR_TX, &route));
    MDRV_TEST_ASSERT_EQ_U32(0U, (uint32_t)route.channel);
    MDRV_TEST_ASSERT_EQ_U32(42U, (uint32_t)route.request);
#endif
    MDRV_TEST_ASSERT_FALSE(mdrv_dma_port_map_uart(MDRV_UART1, MDRV_DIR_BOTH, &route));

    /* Injected init error does not initialize the state */
    cfg = make_valid_cfg(false);
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_push_init_status(MDRV_ERR_BUSY));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_BUSY, mdrv_dma_port_init(&ps, &cfg));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_STATE,
                            mdrv_dma_port_start(&ps, MDRV_DMA_MEM2PERIPH, &cfg, 0x100U, 4U));

    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_init(&ps, &cfg));
    mdrv_dma_port_deinit(&ps);
}

static void test_fake_dma_wait_rearm_spurious_error_and_cache(void) {
    static uint8_t rx_buf[4] = {0U};
    static const uint8_t fill[4] = {0x11U, 0x22U, 0x33U, 0x44U};
    static mdrv_fake_dma_stats_t st;
    static mdrv_host_hook_stats_t hstats;
    mdrv_dma_config_t cfg = make_valid_cfg(false);

    mdrv_fake_dma_reset();
    mdrv_host_hooks_reset();
    mdrv_test_tick_reset(10U);
    mdrv_test_cb_reset(&g_irq_cb);

    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_init(&g_irq_ps, &cfg));

#if defined(MDRV_FAMILY_F4)
    /* F4 DMA1 MEM2MEM is unsupported per RM0383 §9.3.6 */
    {
        static mdrv_dma_port_state_t d1;
        mdrv_dma_config_t c1 = MDRV_DMA_CONFIG_DEFAULT;
        d1.words[0] = 0U;
        c1.ctrl = MDRV_DMA1;
        c1.channel = 0U;
        MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_init(&d1, &c1));
        MDRV_TEST_ASSERT_STATUS(MDRV_ERR_UNSUPPORTED,
                                mdrv_dma_port_start(&d1, MDRV_DMA_MEM2MEM, rx_buf, 0x200U, 4U));
    }
#endif

    /* Injected start failure keeps channel idle and does not count as rearm */
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_push_start_status(MDRV_ERR_DMA));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_DMA,
                            mdrv_dma_port_start(&g_irq_ps, MDRV_DMA_PERIPH2MEM, rx_buf, 0x100U, 4U));

    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_set_rx_fill((uint32_t)cfg.ctrl, cfg.channel, fill, 4U));
    mdrv_dma_port_cache_clean(fill, sizeof(fill));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                            mdrv_dma_port_start(&g_irq_ps, MDRV_DMA_PERIPH2MEM, rx_buf, 0x100U, 4U));

    /* Spurious IRQ returns false and emits no terminal callback */
    MDRV_TEST_ASSERT_TRUE(
        mdrv_fake_dma_trigger_irq((uint32_t)cfg.ctrl, cfg.channel, MDRV_FAKE_DMA_EV_NONE));
    MDRV_TEST_ASSERT_EQ_U32(0U, g_irq_cb.count);

    /* Scripted deterministic wait fires TC on 3rd poll with tick advance */
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_script_wait_event(
        (uint32_t)cfg.ctrl, cfg.channel, 2U, MDRV_FAKE_DMA_EV_TC, 3U));
    mdrv_dma_port_wait_poll(&g_irq_ps);
    MDRV_TEST_ASSERT_EQ_U32(0U, g_irq_cb.count);
    mdrv_dma_port_wait_poll(&g_irq_ps);
    MDRV_TEST_ASSERT_EQ_U32(0U, g_irq_cb.count);
    mdrv_dma_port_wait_poll(&g_irq_ps);
    MDRV_TEST_ASSERT_EQ_U32(1U, g_irq_cb.count);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, g_irq_cb.last_status);
    MDRV_TEST_ASSERT_TRUE(g_irq_cb.last_in_isr);
    MDRV_TEST_ASSERT_EQ_U32(19U, mdrv_test_tick_get_ms());
    MDRV_TEST_ASSERT_MEM_EQ(fill, rx_buf, 4U);

    mdrv_dma_port_cache_invalidate(rx_buf, sizeof(rx_buf));
    mdrv_host_hooks_get_stats(&hstats);
    MDRV_TEST_ASSERT_EQ_U32(1U, hstats.cache_clean_count);
    MDRV_TEST_ASSERT_EQ_U32(1U, hstats.cache_invalidate_count);

    /* Rearm and inject DMA error */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                            mdrv_dma_port_start(&g_irq_ps, MDRV_DMA_PERIPH2MEM, rx_buf, 0x100U, 4U));
    MDRV_TEST_ASSERT_TRUE(
        mdrv_fake_dma_trigger_irq((uint32_t)cfg.ctrl, cfg.channel, MDRV_FAKE_DMA_EV_ERROR));
    MDRV_TEST_ASSERT_EQ_U32(2U, g_irq_cb.count);
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_DMA, g_irq_cb.last_status);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_EVENT_ERROR, g_irq_cb.last_event);

    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_get_slot_stats((uint32_t)cfg.ctrl, cfg.channel, &st));
    MDRV_TEST_ASSERT_EQ_U32(1U, st.spurious_irq_count);
    MDRV_TEST_ASSERT_EQ_U32(1U, st.rearm_count);
    MDRV_TEST_ASSERT_FALSE(st.active);
}

static void test_fake_dma_circular_abort_and_stuck_en_timeout(void) {
    static uint8_t rx_buf[4] = {0U};
    static mdrv_fake_dma_stats_t st;
    mdrv_dma_config_t cfg = make_valid_cfg(true);

    mdrv_fake_dma_reset();
    mdrv_test_tick_reset(100U);
    mdrv_test_cb_reset(&g_irq_cb);

    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_init(&g_irq_ps, &cfg));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_UNSUPPORTED,
                            mdrv_dma_port_start(&g_irq_ps, MDRV_DMA_MEM2MEM, rx_buf, 0x100U, 4U));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                            mdrv_dma_port_start(&g_irq_ps, MDRV_DMA_PERIPH2MEM, rx_buf, 0x100U, 4U));

    /* Circular normal TC wraps non-terminally (no terminal callback, channel stays active) */
    MDRV_TEST_ASSERT_TRUE(
        mdrv_fake_dma_trigger_irq((uint32_t)cfg.ctrl, cfg.channel, MDRV_FAKE_DMA_EV_TC));
    MDRV_TEST_ASSERT_TRUE(
        mdrv_fake_dma_trigger_irq((uint32_t)cfg.ctrl, cfg.channel, MDRV_FAKE_DMA_EV_TC));
    MDRV_TEST_ASSERT_EQ_U32(0U, g_irq_cb.count);
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_get_slot_stats((uint32_t)cfg.ctrl, cfg.channel, &st));
    MDRV_TEST_ASSERT_EQ_U32(2U, st.wrap_count);
    MDRV_TEST_ASSERT_TRUE(st.active);

    /* Stuck EN causes stop() to return TIMEOUT and blocks reuse */
    mdrv_fake_dma_set_en_stuck((uint32_t)cfg.ctrl, cfg.channel, true);
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_TIMEOUT, mdrv_dma_port_stop(&g_irq_ps, 0U));
    MDRV_TEST_ASSERT_EQ_U32(100U, mdrv_test_tick_get_ms());
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_TIMEOUT, mdrv_dma_port_stop(&g_irq_ps, 5U));
    MDRV_TEST_ASSERT_EQ_U32(105U, mdrv_test_tick_get_ms());
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_BUSY,
                            mdrv_dma_port_start(&g_irq_ps, MDRV_DMA_PERIPH2MEM, rx_buf, 0x100U, 4U));

    /* Stop delay > timeout fails; once delay fits, abort succeeds and allows reuse */
    mdrv_fake_dma_set_en_stuck((uint32_t)cfg.ctrl, cfg.channel, false);
    mdrv_fake_dma_set_stop_delay_ms((uint32_t)cfg.ctrl, cfg.channel, 10U);
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_TIMEOUT, mdrv_dma_port_stop(&g_irq_ps, 4U));
    MDRV_TEST_ASSERT_EQ_U32(109U, mdrv_test_tick_get_ms());
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_stop(&g_irq_ps, 12U));
    MDRV_TEST_ASSERT_EQ_U32(119U, mdrv_test_tick_get_ms());
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_get_slot_stats((uint32_t)cfg.ctrl, cfg.channel, &st));
    MDRV_TEST_ASSERT_FALSE(st.active);

    /* Error on circular channel terminates once */
    mdrv_fake_dma_set_stop_delay_ms((uint32_t)cfg.ctrl, cfg.channel, 0U);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                            mdrv_dma_port_start(&g_irq_ps, MDRV_DMA_PERIPH2MEM, rx_buf, 0x100U, 4U));
    MDRV_TEST_ASSERT_TRUE(
        mdrv_fake_dma_trigger_irq((uint32_t)cfg.ctrl, cfg.channel, MDRV_FAKE_DMA_EV_ERROR));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_irq_cb.count);
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_DMA, g_irq_cb.last_status);
}

int main(void) {
    const mdrv_test_case_t cases[] = {
        {"fake_dma_validate_init_and_map", test_fake_dma_validate_init_and_map},
        {"fake_dma_wait_rearm_spurious_error_and_cache",
         test_fake_dma_wait_rearm_spurious_error_and_cache},
        {"fake_dma_circular_abort_and_stuck_en_timeout",
         test_fake_dma_circular_abort_and_stuck_en_timeout},
    };
    return mdrv_test_run_all(cases, sizeof(cases) / sizeof(cases[0]), "fake_dma_port_c11");
}
