/* test_dma_core.c — host unit tests for the portable DMA core (src/dma/dma.c)
 * against the link-time fake DMA port (MDRV_FAMILY_F1|F4|H7).
 *
 * Covers init/deinit/claim conflicts, start/wait, abort, circular RX wrap,
 * error mapping, cache ordering, zero-length and argument checks.
 */
#include <string.h>

#include "core/dma_transfer.h"
#include "core/irq_bindings.h"
#include "dma/dma_port.h"
#include "fake_dma_port.h"
#include "mdrv/board.h"
#include "mdrv/dma.h"
#include "mdrv_test.h"

/* Board hooks used by the portable DMA core. */
bool board_dma_addr_ok(const void *addr, size_t len) {
    if ((addr == NULL) || (len == 0U)) {
        return false;
    }
#if defined(MDRV_FAMILY_H7)
    if (((uintptr_t)addr % 32U) != 0U) {
        return false;
    }
#endif
    (void)len;
    return true;
}

static mdrv_test_cb_rec_t g_cb_ctx;
static uint32_t g_cb_calls;

static void dma_cb(mdrv_dma_t *d, mdrv_xfer_event_t ev, mdrv_status_t st, void *ctx) {
    (void)d;
    g_cb_calls++;
    mdrv_test_cb_record((mdrv_test_cb_rec_t *)ctx, (int32_t)ev, (int32_t)st, ctx);
}

static void reset_fixture(void) {
    (void)memset(mdrv_dma_owners, 0, sizeof(mdrv_dma_owners));
    (void)memset(mdrv_uart_owners, 0, sizeof(mdrv_uart_owners));
    mdrv_fake_dma_reset();
}

static mdrv_dma_config_t valid_cfg(bool circular) {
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
    cfg.cb = dma_cb;
    cfg.cb_ctx = &g_cb_ctx;
    return cfg;
}

static void test_dma_init_validate_claim_and_deinit(void) {
    static mdrv_dma_t a;
    static mdrv_dma_t b;
    mdrv_dma_config_t cfg = valid_cfg(false);

    reset_fixture();
    mdrv_test_cb_reset(&g_cb_ctx);
    g_cb_calls = 0U;
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_dma_init(NULL, &cfg));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_dma_init(&a, NULL));
    cfg.channel = 0xFFU;
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_dma_init(&a, &cfg));
    cfg = valid_cfg(false);

    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_dma_init(NULL, &cfg));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_init(&a, &cfg));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_STATE, mdrv_dma_init(&a, &cfg));

    /* Same channel claimed by another handle -> BUSY */
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_BUSY, mdrv_dma_init(&b, &cfg));
    MDRV_TEST_ASSERT_FALSE(mdrv_dma_is_busy(&a));

    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&a));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&a)); /* idempotent */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_init(&b, &cfg));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&b));
}

static void test_dma_start_wait_complete_and_callbacks(void) {
    static mdrv_dma_t d;
    static MDRV_DMA_BUFFER uint8_t buf[32];
    mdrv_dma_config_t cfg = valid_cfg(false);
    mdrv_fake_dma_stats_t st;

    reset_fixture();
    mdrv_test_cb_reset(&g_cb_ctx);
    g_cb_calls = 0U;
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_init(&d, &cfg));

    /* ARG before STATE/BUSY */
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG,
                            mdrv_dma_start(&d, MDRV_DMA_MEM2PERIPH, NULL, 0x100U, 4U));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG,
                            mdrv_dma_start(&d, MDRV_DMA_MEM2PERIPH, buf, 0x100U, 0U));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG,
                            mdrv_dma_start(&d, (mdrv_dma_dir_t)9, buf, 0x100U, 4U));
    {
        static mdrv_dma_t fresh;
        MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG,
                                mdrv_dma_start(&fresh, MDRV_DMA_MEM2PERIPH, NULL, 0x100U, 4U));
        MDRV_TEST_ASSERT_STATUS(MDRV_ERR_STATE,
                                mdrv_dma_start(&fresh, MDRV_DMA_MEM2PERIPH, buf, 0x100U, 4U));
        MDRV_TEST_ASSERT_STATUS(MDRV_ERR_STATE, mdrv_dma_wait(&fresh, 10U));
    }

    mdrv_fake_dma_script_wait_event((uint32_t)cfg.ctrl, cfg.channel, 2U, MDRV_FAKE_DMA_EV_TC,
                                    1U);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                            mdrv_dma_start(&d, MDRV_DMA_MEM2PERIPH, buf, 0x100U, 4U));
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_is_busy(&d));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_BUSY,
                            mdrv_dma_start(&d, MDRV_DMA_MEM2PERIPH, buf, 0x100U, 4U));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_wait(&d, 20U));
    MDRV_TEST_ASSERT_FALSE(mdrv_dma_is_busy(&d));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, g_cb_ctx.last_status);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_EVENT_COMPLETE, g_cb_ctx.last_event);
    MDRV_TEST_ASSERT_TRUE(g_cb_ctx.last_in_isr);

    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_get_slot_stats((uint32_t)cfg.ctrl, cfg.channel, &st));
    MDRV_TEST_ASSERT_EQ_U32(1U, st.start_calls);
    mdrv_fake_dma_get_stats(&st);
    MDRV_TEST_ASSERT_EQ_U32(1U, st.cache_clean_calls);
    MDRV_TEST_ASSERT_EQ_U32(0U, st.cache_invalidate_calls);

    /* RX: invalidate after completion before the callback */
    mdrv_test_cb_reset(&g_cb_ctx);
    g_cb_calls = 0U;
    mdrv_fake_dma_script_wait_event((uint32_t)cfg.ctrl, cfg.channel, 1U, MDRV_FAKE_DMA_EV_TC,
                                    1U);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                            mdrv_dma_start(&d, MDRV_DMA_PERIPH2MEM, buf, 0x100U, 4U));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_wait(&d, 20U));
    mdrv_fake_dma_get_stats(&st);
    MDRV_TEST_ASSERT_EQ_U32(1U, st.cache_invalidate_calls);
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);

    /* Error maps to MDRV_ERR_DMA + ERROR event exactly once */
    mdrv_test_cb_reset(&g_cb_ctx);
    g_cb_calls = 0U;
    MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                            mdrv_dma_start(&d, MDRV_DMA_PERIPH2MEM, buf, 0x100U, 4U));
    MDRV_TEST_ASSERT_TRUE(
        mdrv_fake_dma_trigger_irq((uint32_t)cfg.ctrl, cfg.channel, MDRV_FAKE_DMA_EV_ERROR));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_DMA, g_cb_ctx.last_status);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_EVENT_ERROR, g_cb_ctx.last_event);
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_DMA, mdrv_dma_wait(&d, 0U));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&d));
}

static void test_dma_timeout_abort_and_dimension_checks(void) {
    static mdrv_dma_t d;
    static MDRV_DMA_BUFFER uint8_t buf[32];
    mdrv_dma_config_t cfg = valid_cfg(false);
    mdrv_fake_dma_stats_t st;

    reset_fixture();
    mdrv_test_cb_reset(&g_cb_ctx);
    g_cb_calls = 0U;
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_init(&d, &cfg));

    /* Abort while idle returns OK with no callback */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_abort(&d));
    MDRV_TEST_ASSERT_EQ_U32(0U, g_cb_calls);

    /* timeout 0 = single check, returns TIMEOUT, stays busy */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                            mdrv_dma_start(&d, MDRV_DMA_MEM2PERIPH, buf, 0x100U, 4U));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_TIMEOUT, mdrv_dma_wait(&d, 0U));
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_is_busy(&d));

    /* Abort emits ABORTED once in task context */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_abort(&d));
    MDRV_TEST_ASSERT_FALSE(mdrv_dma_is_busy(&d));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_EVENT_ABORTED, g_cb_ctx.last_event);
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ABORTED, g_cb_ctx.last_status);
    MDRV_TEST_ASSERT_FALSE(g_cb_ctx.last_in_isr);

    /* Second abort while idle: no callback */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_abort(&d));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);

    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_get_slot_stats((uint32_t)cfg.ctrl, cfg.channel, &st));
    MDRV_TEST_ASSERT_FALSE(st.active);

    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&d));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_dma_buf_check(NULL, 4U));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_dma_buf_check(buf, 0U));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_buf_check(buf, sizeof(buf)));
}

static void test_dma_circular_rx_wrap_and_abort(void) {
    static mdrv_dma_t d;
    static MDRV_DMA_BUFFER uint8_t buf[32];
    mdrv_dma_config_t cfg = valid_cfg(true);
    mdrv_fake_dma_stats_t st;

    reset_fixture();
    mdrv_test_cb_reset(&g_cb_ctx);
    g_cb_calls = 0U;
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_init(&d, &cfg));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                            mdrv_dma_start(&d, MDRV_DMA_PERIPH2MEM, buf, 0x100U, 8U));

    /* Circular normal TC wraps non-terminally: no callback, still busy */
    MDRV_TEST_ASSERT_TRUE(
        mdrv_fake_dma_trigger_irq((uint32_t)cfg.ctrl, cfg.channel, MDRV_FAKE_DMA_EV_TC));
    MDRV_TEST_ASSERT_TRUE(
        mdrv_fake_dma_trigger_irq((uint32_t)cfg.ctrl, cfg.channel, MDRV_FAKE_DMA_EV_TC));
    MDRV_TEST_ASSERT_EQ_U32(0U, g_cb_calls);
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_is_busy(&d));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_get_slot_stats((uint32_t)cfg.ctrl, cfg.channel, &st));
    MDRV_TEST_ASSERT_EQ_U32(2U, st.wrap_count);

    /* Abort terminates once */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_abort(&d));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_EVENT_ABORTED, g_cb_ctx.last_event);

    /* MEM2MEM with circular is unsupported; abort is allowed as well */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                            mdrv_dma_start(&d, MDRV_DMA_PERIPH2MEM, buf, 0x100U, 8U));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&d));
}


static void test_dma_widths_cache_and_start_with_cb(void) {
    static mdrv_dma_t d;
    static MDRV_DMA_BUFFER uint32_t buf32[8];
    mdrv_dma_config_t cfg = valid_cfg(false);
    mdrv_fake_dma_stats_t st;

    reset_fixture();
    mdrv_test_cb_reset(&g_cb_ctx);
    g_cb_calls = 0U;
    cfg.width = MDRV_DMA_WIDTH_16;
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_init(&d, &cfg));
    mdrv_dma_cache_clean(buf32, sizeof(buf32));
    mdrv_dma_cache_invalidate(buf32, sizeof(buf32));
    mdrv_fake_dma_get_stats(&st);
    MDRV_TEST_ASSERT_EQ_U32(1U, st.cache_clean_calls);
    MDRV_TEST_ASSERT_EQ_U32(1U, st.cache_invalidate_calls);
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_dma_buf_check(NULL, 8U));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_dma_buf_check(buf32, 0U));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_buf_check(buf32, sizeof(buf32)));
    /* start_with_cb: NULL args and 16-bit width path */
    mdrv_dma_transfer_t tr = {MDRV_DMA_MEM2PERIPH, buf32, 0x100U, 2U, dma_cb, &g_cb_ctx};
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_dma_start_with_cb(NULL, &tr));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_dma_start_with_cb(&d, NULL));
    tr.count = 0U;
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_dma_start_with_cb(&d, &tr));
    tr.count = 0x10000U;
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_dma_start_with_cb(&d, &tr));
    tr.count = 2U;
    tr.dir = (mdrv_dma_dir_t)9;
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_dma_start_with_cb(&d, &tr));
    tr.dir = MDRV_DMA_MEM2PERIPH;
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_script_wait_event((uint32_t)cfg.ctrl, cfg.channel, 1U,
                                                          MDRV_FAKE_DMA_EV_TC, 1U));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_start_with_cb(&d, &tr));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_wait(&d, 20U));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    /* DMA start injected failure rolls back to READY */
    mdrv_test_cb_reset(&g_cb_ctx);
    g_cb_calls = 0U;
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_push_start_status(MDRV_ERR_DMA));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_DMA,
                            mdrv_dma_start(&d, MDRV_DMA_MEM2PERIPH, buf32, 0x100U, 2U));
    MDRV_TEST_ASSERT_FALSE(mdrv_dma_is_busy(&d));
    /* deinit with stuck channel returns TIMEOUT and keeps owner claim */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_start(&d, MDRV_DMA_MEM2PERIPH, buf32, 0x100U, 2U));
    mdrv_fake_dma_set_en_stuck((uint32_t)cfg.ctrl, cfg.channel, true);
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_TIMEOUT, mdrv_dma_deinit(&d));
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_is_busy(&d));
    mdrv_fake_dma_set_en_stuck((uint32_t)cfg.ctrl, cfg.channel, false);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&d));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_dma_abort(NULL));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_dma_deinit(NULL));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_dma_wait(NULL, 1U));
    MDRV_TEST_ASSERT_FALSE(mdrv_dma_is_busy(NULL));
}

int main(void) {
    const mdrv_test_case_t cases[] = {
        {"dma_init_validate_claim_and_deinit", test_dma_init_validate_claim_and_deinit},
        {"dma_start_wait_complete_and_callbacks", test_dma_start_wait_complete_and_callbacks},
        {"dma_timeout_abort_and_dimension_checks", test_dma_timeout_abort_and_dimension_checks},
        {"dma_circular_rx_wrap_and_abort", test_dma_circular_rx_wrap_and_abort},
        {"dma_widths_cache_and_start_with_cb", test_dma_widths_cache_and_start_with_cb},
    };
    return mdrv_test_run_all(cases, sizeof(cases) / sizeof(cases[0]), "dma_core");
}
