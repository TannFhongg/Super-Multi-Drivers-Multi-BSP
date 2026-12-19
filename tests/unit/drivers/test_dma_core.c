/* test_dma_core.c — host unit tests for the portable DMA core (src/dma/dma.c)
 * against the link-time fake DMA port (MDRV_FAMILY_F1|F4|H7).
 *
 * Covers init/deinit/claim conflicts, start/wait, abort, circular RX wrap and
 * reuse, error mapping, cache ordering and lengths (width + priority),
 * buffer bounds/alignment, MEM2MEM, and the REQ-ARCH-DRV-003 section 2.5
 * owner-lifetime / stop-timeout / exactly-once callback contract.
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

/* Simulated 32-bit periph_addr used as the MEM2MEM memory source. The public
 * API takes a 32-bit address; the portable core widens it back to a pointer
 * (as on the 32-bit target), so on the 64-bit host it cannot be a host
 * pointer. 0x20004000 is non-zero, 32-byte aligned (H7 board rule) and does
 * not wrap for the small transfer lengths used here; the board stub and the
 * fake port never dereference it. */
#define DMA_SIM_SRC_ADDR 0x20004000U

static mdrv_test_cb_rec_t g_cb_ctx;
static uint32_t g_cb_calls;

/* Second recorder for start_with_cb transfers (kept separate from the handle cb). */
static mdrv_test_cb_rec_t g_xfer_ctx;
static uint32_t g_xfer_calls;

static void dma_cb(mdrv_dma_t *d, mdrv_xfer_event_t ev, mdrv_status_t st, void *ctx) {
    (void)d;
    g_cb_calls++;
    mdrv_test_cb_record((mdrv_test_cb_rec_t *)ctx, (int32_t)ev, (int32_t)st, ctx);
}

static void dma_xfer_cb(mdrv_dma_t *d, mdrv_xfer_event_t ev, mdrv_status_t st, void *ctx) {
    (void)d;
    g_xfer_calls++;
    mdrv_test_cb_record((mdrv_test_cb_rec_t *)ctx, (int32_t)ev, (int32_t)st, ctx);
}

static void reset_fixture(void) {
    (void)memset(mdrv_dma_owners, 0, sizeof(mdrv_dma_owners));
    (void)memset(mdrv_uart_owners, 0, sizeof(mdrv_uart_owners));
    mdrv_fake_dma_reset();
    mdrv_test_cb_reset(&g_cb_ctx);
    mdrv_test_cb_reset(&g_xfer_ctx);
    g_cb_calls = 0U;
    g_xfer_calls = 0U;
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

/* Secondary channel on the same controller as valid_cfg() (for owner/clock tests). */
static mdrv_dma_config_t peer_cfg(bool circular) {
    mdrv_dma_config_t cfg = valid_cfg(circular);
#if defined(MDRV_FAMILY_F1)
    cfg.ctrl = MDRV_DMA1;
    cfg.channel = 5U;
    cfg.request = 0U;
#elif defined(MDRV_FAMILY_F4)
    cfg.ctrl = MDRV_DMA2;
    cfg.channel = 6U;
    cfg.request = 4U;
#else
    cfg.ctrl = MDRV_DMA1;
    cfg.channel = 1U;
    cfg.request = 41U;
#endif
    return cfg;
}

/* Third channel on the same controller as valid_cfg()/peer_cfg() (distinct
 * from both), used where a free slot on that controller is needed. */
static mdrv_dma_config_t third_cfg(void) {
    mdrv_dma_config_t cfg = valid_cfg(false);
#if defined(MDRV_FAMILY_F1)
    cfg.ctrl = MDRV_DMA1;
    cfg.channel = 6U;
    cfg.request = 0U;
#elif defined(MDRV_FAMILY_F4)
    cfg.ctrl = MDRV_DMA2;
    cfg.channel = 5U;
    cfg.request = 4U;
#else
    cfg.ctrl = MDRV_DMA1;
    cfg.channel = 2U;
    cfg.request = 44U;
#endif
    return cfg;
}

#if defined(MDRV_FAMILY_F4) && MDRV_FAMILY_F4
static mdrv_dma_config_t slot_cfg(uint32_t ctrl, uint8_t channel, uint8_t request) {
    mdrv_dma_config_t cfg = valid_cfg(false);
    cfg.ctrl = (mdrv_dma_ctrl_t)ctrl;
    cfg.channel = channel;
    cfg.request = request;
    return cfg;
}
#endif

/* ------------------------------------------------------------------------- */
/* Baselines                                                                  */
/* ------------------------------------------------------------------------- */

static void test_dma_init_validate_claim_and_deinit(void) {
    static mdrv_dma_t a;
    static mdrv_dma_t b;
    mdrv_dma_config_t cfg = valid_cfg(false);

    reset_fixture();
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
    static mdrv_fake_dma_stats_t st;

    reset_fixture();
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
    static mdrv_fake_dma_stats_t st;

    reset_fixture();
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_init(&d, &cfg));

    /* Abort while idle returns OK with no callback */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_abort(&d));
    MDRV_TEST_ASSERT_EQ_U32(0U, g_cb_calls);

    /* timeout 0 = single check, returns TIMEOUT, stays busy */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                            mdrv_dma_start(&d, MDRV_DMA_MEM2PERIPH, buf, 0x100U, 4U));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_TIMEOUT, mdrv_dma_wait(&d, 0U));
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_is_busy(&d));

    /* Abort emits ABORTED once in task context, keeps the handle + owner slot */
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
    static mdrv_fake_dma_stats_t st;

    reset_fixture();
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

    /* Abort terminates once (task context), keeps the handle initialised */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_abort(&d));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_EVENT_ABORTED, g_cb_ctx.last_event);
    MDRV_TEST_ASSERT_FALSE(g_cb_ctx.last_in_isr);
    MDRV_TEST_ASSERT_FALSE(mdrv_dma_is_busy(&d));

    /* A successful abort keeps the handle initialised and the claim held:
     * re-starting the same handle must work and must not re-init. */
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_STATE, mdrv_dma_init(&d, &cfg));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                            mdrv_dma_start(&d, MDRV_DMA_PERIPH2MEM, buf, 0x100U, 8U));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_abort(&d));
    MDRV_TEST_ASSERT_EQ_U32(2U, g_cb_calls);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&d));
}

static void test_dma_widths_cache_and_start_with_cb(void) {
    static mdrv_dma_t d;
    static MDRV_DMA_BUFFER uint32_t buf32[8];
    mdrv_dma_config_t cfg = valid_cfg(false);
    static mdrv_fake_dma_stats_t st;

    reset_fixture();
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
    /* start_with_cb: NULL args and 16-bit width path; per-transfer callback is
     * used and the configured handle callback is not invoked. */
    mdrv_dma_transfer_t tr = {MDRV_DMA_MEM2PERIPH, buf32, 0x100U, 2U, dma_xfer_cb, &g_xfer_ctx};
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
    MDRV_TEST_ASSERT_EQ_U32(1U, g_xfer_calls);
    MDRV_TEST_ASSERT_EQ_U32(0U, g_cb_calls);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_EVENT_COMPLETE, g_xfer_ctx.last_event);
    MDRV_TEST_ASSERT_TRUE(g_xfer_ctx.last_in_isr);
    /* The configured handle callback is used again by a later plain start. */
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_script_wait_event((uint32_t)cfg.ctrl, cfg.channel, 1U,
                                                          MDRV_FAKE_DMA_EV_TC, 1U));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                            mdrv_dma_start(&d, MDRV_DMA_MEM2PERIPH, buf32, 0x100U, 2U));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_wait(&d, 20U));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_EQ_U32(1U, g_xfer_calls);
    /* DMA start injected failure rolls back to READY */
    mdrv_test_cb_reset(&g_cb_ctx);
    g_cb_calls = 0U;
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_push_start_status(MDRV_ERR_DMA));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_DMA,
                            mdrv_dma_start(&d, MDRV_DMA_MEM2PERIPH, buf32, 0x100U, 2U));
    MDRV_TEST_ASSERT_FALSE(mdrv_dma_is_busy(&d));
    MDRV_TEST_ASSERT_EQ_U32(0U, g_cb_calls);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&d));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_dma_abort(NULL));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_dma_deinit(NULL));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_dma_wait(NULL, 1U));
    MDRV_TEST_ASSERT_FALSE(mdrv_dma_is_busy(NULL));
}

/* ------------------------------------------------------------------------- */
/* Wait: MDRV_TIMEOUT_FOREVER and bounded timeouts                            */
/* ------------------------------------------------------------------------- */

/* Coordinator scenario 1 (REQ-QA-DRV-003 section 3.1): a delayed TC must not
 * be reported as TIMEOUT when the caller waits forever. */
static void test_dma_wait_forever_delayed_tc(void) {
    static mdrv_dma_t d;
    static MDRV_DMA_BUFFER uint8_t buf[64];
    mdrv_dma_config_t cfg = valid_cfg(false);

    reset_fixture();
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_init(&d, &cfg));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_script_wait_event((uint32_t)cfg.ctrl, cfg.channel, 2U,
                                                          MDRV_FAKE_DMA_EV_TC, 1U));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                            mdrv_dma_start(&d, MDRV_DMA_MEM2PERIPH, buf, 0x100U, 8U));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_wait(&d, MDRV_TIMEOUT_FOREVER));
    MDRV_TEST_ASSERT_FALSE(mdrv_dma_is_busy(&d));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_EVENT_COMPLETE, g_cb_ctx.last_event);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, g_cb_ctx.last_status);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&d));
}

/* A bounded wait that expires before the TC is delivered returns TIMEOUT, keeps
 * the handle busy and emits no callback; a later bounded wait observes the TC
 * and delivers COMPLETE exactly once. */
static void test_dma_wait_bounded_then_late_tc(void) {
    static mdrv_dma_t d;
    static MDRV_DMA_BUFFER uint8_t buf[64];
    mdrv_dma_config_t cfg = valid_cfg(false);

    reset_fixture();
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_init(&d, &cfg));
    /* TC appears on poll 13 (poll 0 is the check at t=0, then one tick per poll). */
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_script_wait_event((uint32_t)cfg.ctrl, cfg.channel, 12U,
                                                          MDRV_FAKE_DMA_EV_TC, 1U));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                            mdrv_dma_start(&d, MDRV_DMA_MEM2PERIPH, buf, 0x100U, 8U));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_TIMEOUT, mdrv_dma_wait(&d, 8U));
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_is_busy(&d));
    MDRV_TEST_ASSERT_EQ_U32(0U, g_cb_calls);
    /* Non-blocking check on the still-active transfer reports TIMEOUT again. */
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_TIMEOUT, mdrv_dma_wait(&d, 0U));
    MDRV_TEST_ASSERT_EQ_U32(0U, g_cb_calls);
    /* The same transfer now completes within a generous bound. */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_wait(&d, 200U));
    MDRV_TEST_ASSERT_FALSE(mdrv_dma_is_busy(&d));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_EVENT_COMPLETE, g_cb_ctx.last_event);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&d));
}

/* ------------------------------------------------------------------------- */
/* Circular reuse                                                             */
/* ------------------------------------------------------------------------- */

/* Coordinator scenario 2 (REQ-QA-DRV-003 section 3.2): circular init/deinit
 * must release the owner slot so the same channel can be re-initialised. */
static void test_dma_circular_init_deinit_reinit(void) {
    static mdrv_dma_t d;
    static mdrv_dma_t other;
    static MDRV_DMA_BUFFER uint8_t buf[64];
    mdrv_dma_config_t cfg = valid_cfg(true);
    static mdrv_fake_dma_stats_t st;

    reset_fixture();
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_init(&d, &cfg));
    /* The circular handle owns the channel: another handle is refused BUSY. */
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_BUSY, mdrv_dma_init(&other, &cfg));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&d));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_get_slot_stats((uint32_t)cfg.ctrl, cfg.channel, &st));
    MDRV_TEST_ASSERT_FALSE(st.initialized);
    MDRV_TEST_ASSERT_EQ_U32(1U, st.deinit_calls);

    /* Re-init the same channel with the same handle and with another handle. */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_init(&d, &cfg));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_STATE, mdrv_dma_init(&d, &cfg));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&d));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_init(&other, &cfg));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&other));

    /* A circular handle that ran a transfer also releases cleanly. */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_init(&d, &cfg));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                            mdrv_dma_start(&d, MDRV_DMA_PERIPH2MEM, buf, 0x100U, 8U));
    MDRV_TEST_ASSERT_TRUE(
        mdrv_fake_dma_trigger_irq((uint32_t)cfg.ctrl, cfg.channel, MDRV_FAKE_DMA_EV_TC));
    MDRV_TEST_ASSERT_EQ_U32(0U, g_cb_calls);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&d));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_EVENT_ABORTED, g_cb_ctx.last_event);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_init(&d, &cfg));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&d));
}

/* Circular mode must reject MEM2MEM with UNSUPPORTED and leave the handle
 * untouched (still READY, no hardware start, no cache maintenance). */
static void test_dma_circular_rejects_mem2mem(void) {
    static mdrv_dma_t d;
    static MDRV_DMA_BUFFER uint8_t dst[32];
    mdrv_dma_config_t cfg = valid_cfg(true);
    static mdrv_fake_dma_stats_t st;

    reset_fixture();
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_init(&d, &cfg));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_UNSUPPORTED,
                            mdrv_dma_start(&d, MDRV_DMA_MEM2MEM, dst, DMA_SIM_SRC_ADDR, 8U));
    MDRV_TEST_ASSERT_FALSE(mdrv_dma_is_busy(&d));
    MDRV_TEST_ASSERT_EQ_U32(0U, g_cb_calls);
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_get_slot_stats((uint32_t)cfg.ctrl, cfg.channel, &st));
    MDRV_TEST_ASSERT_EQ_U32(0U, st.start_calls);
    mdrv_fake_dma_get_stats(&st);
    MDRV_TEST_ASSERT_EQ_U32(0U, st.cache_clean_calls);
    MDRV_TEST_ASSERT_EQ_U32(0U, st.cache_invalidate_calls);
    /* A supported circular RX start still works on the same handle afterwards. */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                            mdrv_dma_start(&d, MDRV_DMA_PERIPH2MEM, dst, 0x100U, 8U));
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_is_busy(&d));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&d));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_EVENT_ABORTED, g_cb_ctx.last_event);
}

/* ------------------------------------------------------------------------- */
/* Width + priority: cache lengths and buffer bounds                          */
/* ------------------------------------------------------------------------- */

/* Coordinator scenario 3 (REQ-QA-DRV-003 section 3.3): the priority field
 * must not leak into the decoded item width. 8 x 32-bit items = 32 bytes. */
static void test_dma_width32_prio_high_cache_lengths(void) {
    static mdrv_dma_t d;
    static MDRV_DMA_BUFFER uint32_t buf32[8];
    mdrv_dma_config_t cfg = valid_cfg(false);
    static mdrv_fake_dma_stats_t st;

    reset_fixture();
    cfg.width = MDRV_DMA_WIDTH_32;
    cfg.priority = MDRV_DMA_PRIO_HIGH;
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_init(&d, &cfg));

    /* TX cleans exactly count * 4 bytes before the channel is enabled. */
    mdrv_fake_dma_script_wait_event((uint32_t)cfg.ctrl, cfg.channel, 1U, MDRV_FAKE_DMA_EV_TC, 1U);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                            mdrv_dma_start(&d, MDRV_DMA_MEM2PERIPH, buf32, 0x100U, 8U));
    mdrv_fake_dma_get_stats(&st);
    MDRV_TEST_ASSERT_EQ_U32(1U, st.cache_clean_calls);
    MDRV_TEST_ASSERT_EQ_SIZE(32U, st.last_cache_len);
    MDRV_TEST_ASSERT_EQ_U32(0U, st.cache_invalidate_calls);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_wait(&d, 20U));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);

    /* RX invalidates exactly count * 4 bytes at completion. */
    mdrv_fake_dma_script_wait_event((uint32_t)cfg.ctrl, cfg.channel, 1U, MDRV_FAKE_DMA_EV_TC, 1U);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                            mdrv_dma_start(&d, MDRV_DMA_PERIPH2MEM, buf32, 0x100U, 8U));
    mdrv_fake_dma_get_stats(&st);
    MDRV_TEST_ASSERT_EQ_U32(1U, st.cache_clean_calls);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_wait(&d, 20U));
    mdrv_fake_dma_get_stats(&st);
    MDRV_TEST_ASSERT_EQ_U32(1U, st.cache_invalidate_calls);
    MDRV_TEST_ASSERT_EQ_SIZE(32U, st.last_cache_len);
    MDRV_TEST_ASSERT_EQ_U32(2U, g_cb_calls);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&d));
}

/* Every priority value with 16-bit width: cache length is count * 2. */
static void test_dma_width16_all_priorities_cache_length(void) {
    static mdrv_dma_t d;
    static MDRV_DMA_BUFFER uint16_t buf16[16];
    const mdrv_dma_prio_t prios[] = {MDRV_DMA_PRIO_LOW, MDRV_DMA_PRIO_MEDIUM,
                                     MDRV_DMA_PRIO_HIGH, MDRV_DMA_PRIO_VERY_HIGH};
    static mdrv_fake_dma_stats_t st;

    reset_fixture();
    for (size_t i = 0U; i < (sizeof(prios) / sizeof(prios[0])); i++) {
        mdrv_dma_config_t cfg = valid_cfg(false);
        cfg.width = MDRV_DMA_WIDTH_16;
        cfg.priority = prios[i];
        MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_init(&d, &cfg));
        MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_script_wait_event((uint32_t)cfg.ctrl, cfg.channel,
                                                              1U, MDRV_FAKE_DMA_EV_TC, 1U));
        MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                                mdrv_dma_start(&d, MDRV_DMA_MEM2PERIPH, buf16, 0x100U, 5U));
        mdrv_fake_dma_get_stats(&st);
        MDRV_TEST_ASSERT_EQ_SIZE(10U, st.last_cache_len);
        MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_wait(&d, 20U));
        MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_script_wait_event((uint32_t)cfg.ctrl, cfg.channel,
                                                              1U, MDRV_FAKE_DMA_EV_TC, 1U));
        MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                                mdrv_dma_start(&d, MDRV_DMA_PERIPH2MEM, buf16, 0x100U, 5U));
        MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_wait(&d, 20U));
        mdrv_fake_dma_get_stats(&st);
        MDRV_TEST_ASSERT_EQ_SIZE(10U, st.last_cache_len);
        MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&d));
    }
    MDRV_TEST_ASSERT_EQ_U32(8U, g_cb_calls);
}

/* Width determines the byte bounds checked against board_dma_addr_ok. The
 * board rule on H7 requires 32-byte alignment; a one-byte-misaligned pointer
 * must be rejected for any non-zero byte count, and an oversized range (count
 * near 0xFFFF with the widest item) must be rejected when the range wraps. */
static void test_dma_width_priority_buffer_bounds(void) {
    static mdrv_dma_t d;
    static MDRV_DMA_BUFFER uint8_t buf[64];
    mdrv_dma_config_t cfg = valid_cfg(false);
    static mdrv_fake_dma_stats_t st;

    reset_fixture();
    cfg.width = MDRV_DMA_WIDTH_32;
    cfg.priority = MDRV_DMA_PRIO_HIGH;
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_init(&d, &cfg));

    /* Address wrap: 0xFFFF items of 4 bytes from a near-top address must be
     * rejected as ARG before any cache clean or hardware start. */
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG,
                            mdrv_dma_start(&d, MDRV_DMA_MEM2PERIPH,
                                           (const void *)(uintptr_t)(UINTPTR_MAX - 7U), 0x100U,
                                           0xFFFFU));
    MDRV_TEST_ASSERT_FALSE(mdrv_dma_is_busy(&d));
    mdrv_fake_dma_get_stats(&st);
    MDRV_TEST_ASSERT_EQ_U32(0U, st.cache_clean_calls);
    MDRV_TEST_ASSERT_EQ_U32(0U, st.start_calls);

#if defined(MDRV_FAMILY_H7)
    /* H7 board rule: 32-byte alignment. buf + 1 is rejected for every width,
     * and the whole aligned buffer is accepted only up to its real size. */
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG,
                            mdrv_dma_start(&d, MDRV_DMA_MEM2PERIPH, &buf[1], 0x100U, 1U));
    mdrv_fake_dma_get_stats(&st);
    MDRV_TEST_ASSERT_EQ_U32(0U, st.cache_clean_calls);
    MDRV_TEST_ASSERT_EQ_U32(0U, st.start_calls);
    (void)buf;
#else
    /* F1/F4 accept unaligned ranges; the 4-byte aligned buffer is valid. */
    (void)buf;
#endif

    /* The configured width+priority must not turn a valid 64-byte buffer of
     * 16 x 32-bit items into a rejected range or a partial cache clean. */
    mdrv_fake_dma_script_wait_event((uint32_t)cfg.ctrl, cfg.channel, 1U, MDRV_FAKE_DMA_EV_TC, 1U);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                            mdrv_dma_start(&d, MDRV_DMA_MEM2PERIPH, buf, 0x100U, 16U));
    mdrv_fake_dma_get_stats(&st);
    MDRV_TEST_ASSERT_EQ_SIZE(64U, st.last_cache_len);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_wait(&d, 20U));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&d));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
}

/* ------------------------------------------------------------------------- */
/* MEM2MEM                                                                    */
/* ------------------------------------------------------------------------- */

/* F4 RM0383 section 9.3.6: DMA1 does not support memory-to-memory; DMA2 does.
 * On every family a MEM2MEM transfer on a MEM2MEM-capable channel cleans the
 * source (periph_addr) and invalidates the destination before the callback;
 * the same F4 DMA1 path is covered by test_dma_mem2mem_f4_dma1_unsupported. */
static void test_dma_mem2mem_start_and_cache(void) {
    static mdrv_dma_t d;
    static MDRV_DMA_BUFFER uint8_t dst[32];
    mdrv_dma_config_t cfg = valid_cfg(false);
    static mdrv_fake_dma_stats_t st;

    reset_fixture();
    (void)memset(dst, 0U, sizeof(dst));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_init(&d, &cfg));

    /* MEM2MEM acceptance depends on the family: F4 DMA2 (valid_cfg) supports
     * it; F1 DMA1 and H7 DMA1 also support it in the fake port. */
    mdrv_fake_dma_script_wait_event((uint32_t)cfg.ctrl, cfg.channel, 1U, MDRV_FAKE_DMA_EV_TC, 1U);
    MDRV_TEST_ASSERT_STATUS(
        MDRV_OK, mdrv_dma_start(&d, MDRV_DMA_MEM2MEM, dst, DMA_SIM_SRC_ADDR, 8U));
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_is_busy(&d));
    /* Source (periph_addr) is the memory source for MEM2MEM: it is validated
     * and cache-cleaned before start with count * 1 bytes, and the clean uses
     * exactly the 32-bit source address passed in (never the destination). */
    mdrv_fake_dma_get_stats(&st);
    MDRV_TEST_ASSERT_EQ_U32(1U, st.cache_clean_calls);
    MDRV_TEST_ASSERT_EQ_SIZE(8U, st.last_cache_len);
    MDRV_TEST_ASSERT_EQ_U32(DMA_SIM_SRC_ADDR, (uint32_t)(uintptr_t)st.last_cache_addr);
    MDRV_TEST_ASSERT_TRUE(st.last_cache_addr != (const void *)dst);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_wait(&d, 20U));
    /* Destination is cache-invalidated at completion before the callback. */
    mdrv_fake_dma_get_stats(&st);
    MDRV_TEST_ASSERT_EQ_U32(1U, st.cache_invalidate_calls);
    MDRV_TEST_ASSERT_EQ_SIZE(8U, st.last_cache_len);
    MDRV_TEST_ASSERT_TRUE(st.last_cache_addr == (const void *)dst);
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_EVENT_COMPLETE, g_cb_ctx.last_event);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, g_cb_ctx.last_status);

#if defined(MDRV_FAMILY_H7)
    /* MEM2MEM source follows the board alignment rule on H7. */
    MDRV_TEST_ASSERT_STATUS(
        MDRV_ERR_ARG,
        mdrv_dma_start(&d, MDRV_DMA_MEM2MEM, dst, (DMA_SIM_SRC_ADDR + 1U), 8U));
    MDRV_TEST_ASSERT_FALSE(mdrv_dma_is_busy(&d));
#endif
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&d));
}

#if defined(MDRV_FAMILY_F4) && MDRV_FAMILY_F4
/* F4 DMA1 MEM2MEM is rejected by the backend (RM0383 section 9.3.6). Per
 * dma.h, an UNSUPPORTED start is rejected before touching hardware and must
 * leave the handle completely unchanged (byte-identical) with no callback;
 * the handle must remain READY and usable. */
static void test_dma_mem2mem_f4_dma1_unsupported(void) {
    static mdrv_dma_t d;
    static mdrv_dma_t before;
    static MDRV_DMA_BUFFER uint8_t dst[32];
    mdrv_dma_config_t cfg = slot_cfg((uint32_t)MDRV_DMA1, 3U, 0U);
    static mdrv_fake_dma_stats_t st;

    reset_fixture();
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_init(&d, &cfg));
    (void)memcpy(&before, &d, sizeof(d));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_UNSUPPORTED,
                            mdrv_dma_start(&d, MDRV_DMA_MEM2MEM, dst, DMA_SIM_SRC_ADDR, 8U));
    /* The rejected start leaves the handle byte-identical. */
    MDRV_TEST_ASSERT_EQ_U32(0, memcmp(&d, &before, sizeof(d)));
    MDRV_TEST_ASSERT_FALSE(mdrv_dma_is_busy(&d));
    MDRV_TEST_ASSERT_EQ_U32(0U, g_cb_calls);
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_get_slot_stats((uint32_t)cfg.ctrl, cfg.channel, &st));
    MDRV_TEST_ASSERT_FALSE(st.active);
    /* Handle stays READY: a normal TX start on the same handle succeeds. */
    mdrv_fake_dma_script_wait_event((uint32_t)cfg.ctrl, cfg.channel, 1U, MDRV_FAKE_DMA_EV_TC, 1U);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                            mdrv_dma_start(&d, MDRV_DMA_MEM2PERIPH, dst, 0x100U, 4U));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_wait(&d, 20U));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&d));
}
#endif

/* REQ-ARCH-DRV-003 section 2.5.2: init failure rolls back only the new claim,
 * leaves the handle uninitialised and emits no callback; a failed init must
 * never disturb an existing owner. */
static void test_dma_init_failure_rollback(void) {
    static mdrv_dma_t d;
    static mdrv_dma_t other;
    static MDRV_DMA_BUFFER uint8_t buf[32];
    mdrv_dma_config_t cfg = valid_cfg(false);
    static mdrv_fake_dma_stats_t st;

    reset_fixture();
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_push_init_status(MDRV_ERR_TIMEOUT));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_TIMEOUT, mdrv_dma_init(&d, &cfg));
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_owners[(uint32_t)cfg.ctrl][cfg.channel] == NULL);
    MDRV_TEST_ASSERT_FALSE(mdrv_dma_is_busy(&d));
    MDRV_TEST_ASSERT_EQ_U32(0U, g_cb_calls);
    /* Not initialised: lifecycle calls report STATE, deinit is a no-op. */
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_STATE,
                            mdrv_dma_start(&d, MDRV_DMA_MEM2PERIPH, buf, 0x100U, 4U));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&d));
    /* The rolled-back slot can be claimed by another handle. */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_init(&other, &cfg));

    /* A BUSY or STATE rejection of a second init never clears the owner. */
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_BUSY, mdrv_dma_init(&d, &cfg));
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_owners[(uint32_t)cfg.ctrl][cfg.channel] == &other);
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_STATE, mdrv_dma_init(&other, &cfg));
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_owners[(uint32_t)cfg.ctrl][cfg.channel] == &other);

    mdrv_fake_dma_get_stats(&st);
    MDRV_TEST_ASSERT_EQ_U32(0U, st.deinit_calls);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&other));
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_owners[(uint32_t)cfg.ctrl][cfg.channel] == NULL);
}

/* ------------------------------------------------------------------------- */
/* Rejected starts leave the active transfer untouched                         */
/* ------------------------------------------------------------------------- */

/* REQ-ARCH-DRV-003 section 2.5.2: a start rejected with BUSY/ARG/UNSUPPORTED
 * must leave the in-flight transfer completely untouched: same buffer/ctx,
 * same hardware transfer, one COMPLETE callback at the end. */
static void test_dma_start_rejected_while_active_untouched(void) {
    static mdrv_dma_t d;
    static MDRV_DMA_BUFFER uint8_t buf_a[32];
    static MDRV_DMA_BUFFER uint8_t buf_b[32];
    mdrv_dma_config_t cfg = valid_cfg(false);
    static mdrv_fake_dma_stats_t st;

    reset_fixture();
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_init(&d, &cfg));
    /* No wait script: the first transfer stays active until we trigger TC. */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                            mdrv_dma_start(&d, MDRV_DMA_MEM2PERIPH, buf_a, 0x100U, 8U));
    mdrv_fake_dma_get_stats(&st);
    MDRV_TEST_ASSERT_EQ_U32(1U, st.start_calls);
    MDRV_TEST_ASSERT_EQ_U32(1U, st.cache_clean_calls);
    MDRV_TEST_ASSERT_EQ_SIZE(8U, st.last_cache_len);

    /* BUSY start with a different buffer: must not clean buf_b, must not call
     * the port start again and must not overwrite the active transfer. */
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_BUSY,
                            mdrv_dma_start(&d, MDRV_DMA_PERIPH2MEM, buf_b, 0x200U, 16U));
    mdrv_fake_dma_get_stats(&st);
    MDRV_TEST_ASSERT_EQ_U32(1U, st.start_calls);
    MDRV_TEST_ASSERT_EQ_U32(1U, st.cache_clean_calls);
    MDRV_TEST_ASSERT_EQ_SIZE(8U, st.last_cache_len);
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_is_busy(&d));

    /* ARG start (bad direction, count) while active: precedence ARG first. */
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG,
                            mdrv_dma_start(&d, (mdrv_dma_dir_t)9, buf_b, 0x200U, 4U));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG,
                            mdrv_dma_start(&d, MDRV_DMA_MEM2PERIPH, buf_b, 0x200U, 0U));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG,
                            mdrv_dma_start(&d, MDRV_DMA_MEM2PERIPH, NULL, 0x200U, 4U));
    /* BUSY precedes UNSUPPORTED only when circular+MEM2MEM does not apply;
     * here the handle is plain, so MEM2MEM is accepted on DMA2/F4, DMA1/F1,H7
     * but BUSY must win because the transfer is active. */
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_BUSY,
                            mdrv_dma_start(&d, MDRV_DMA_MEM2MEM, buf_b, (uint32_t)(uintptr_t)buf_a,
                                           4U));
    mdrv_fake_dma_get_stats(&st);
    MDRV_TEST_ASSERT_EQ_U32(1U, st.start_calls);
    MDRV_TEST_ASSERT_EQ_U32(1U, st.cache_clean_calls);
    MDRV_TEST_ASSERT_EQ_U32(0U, g_cb_calls);

    /* The original transfer still completes with its original buffer/ctx. */
    MDRV_TEST_ASSERT_TRUE(
        mdrv_fake_dma_trigger_irq((uint32_t)cfg.ctrl, cfg.channel, MDRV_FAKE_DMA_EV_TC));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_EVENT_COMPLETE, g_cb_ctx.last_event);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, g_cb_ctx.last_status);
    MDRV_TEST_ASSERT_TRUE(g_cb_ctx.last_ctx == &g_cb_ctx);
    mdrv_fake_dma_get_slot_stats((uint32_t)cfg.ctrl, cfg.channel, &st);
    MDRV_TEST_ASSERT_TRUE(st.last_mem == (const void *)buf_a);
    MDRV_TEST_ASSERT_EQ_U32(0x100U, st.last_periph_addr);
    MDRV_TEST_ASSERT_EQ_U32(8U, st.last_count);
    MDRV_TEST_ASSERT_FALSE(mdrv_dma_is_busy(&d));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&d));
}

/* ------------------------------------------------------------------------- */
/* Stop timeout: abort vs deinit retries, exactly-once, owner lifetime        */
/* ------------------------------------------------------------------------- */

/* REQ-ARCH-DRV-003 section 2.5.3, abort path:
 * 1. abort with EN stuck returns TIMEOUT, emits no ABORTED, keeps busy/claim;
 * 2. abort retry after EN clears emits ABORTED exactly once and returns OK,
 *    keeping the handle initialised and the owner slot claimed;
 * 3. the handle is reusable (start/wait) and the slot is released only by a
 *    successful deinit. */
static void test_dma_stop_timeout_abort_retry(void) {
    static mdrv_dma_t d;
    static mdrv_dma_t other;
    static MDRV_DMA_BUFFER uint8_t buf[32];
    mdrv_dma_config_t cfg = valid_cfg(false);
    static mdrv_fake_dma_stats_t st;

    reset_fixture();
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_init(&d, &cfg));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                            mdrv_dma_start(&d, MDRV_DMA_PERIPH2MEM, buf, 0x100U, 8U));
    mdrv_fake_dma_set_en_stuck((uint32_t)cfg.ctrl, cfg.channel, true);

    /* First abort: bounded stop times out -> TIMEOUT, no callback yet. */
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_TIMEOUT, mdrv_dma_abort(&d));
    MDRV_TEST_ASSERT_EQ_U32(0U, g_cb_calls);
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_is_busy(&d));
    /* The bounded stop requested a positive timeout from the port. */
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_get_slot_stats((uint32_t)cfg.ctrl, cfg.channel, &st));
    MDRV_TEST_ASSERT_EQ_U32(1U, st.stop_calls);
    MDRV_TEST_ASSERT_TRUE(st.last_stop_timeout_ms > 0U);
    MDRV_TEST_ASSERT_TRUE(st.last_stop_timeout_ms != MDRV_TIMEOUT_FOREVER);
    /* Owner slot and claim are retained: another handle cannot take it. */
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_owners[(uint32_t)cfg.ctrl][cfg.channel] == &d);
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_BUSY, mdrv_dma_init(&other, &cfg));
    /* Late IRQ while stuck must not deliver a terminal callback. */
    MDRV_TEST_ASSERT_TRUE(
        mdrv_fake_dma_trigger_irq((uint32_t)cfg.ctrl, cfg.channel, MDRV_FAKE_DMA_EV_TC));
    MDRV_TEST_ASSERT_EQ_U32(0U, g_cb_calls);
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_is_busy(&d));

    /* EN clears: the abort retry delivers ABORTED exactly once, keeps the
     * handle initialised and the owner slot claimed. */
    mdrv_fake_dma_set_en_stuck((uint32_t)cfg.ctrl, cfg.channel, false);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_abort(&d));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_EVENT_ABORTED, g_cb_ctx.last_event);
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ABORTED, g_cb_ctx.last_status);
    MDRV_TEST_ASSERT_FALSE(g_cb_ctx.last_in_isr);
    MDRV_TEST_ASSERT_FALSE(mdrv_dma_is_busy(&d));
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_owners[(uint32_t)cfg.ctrl][cfg.channel] == &d);
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_STATE, mdrv_dma_init(&d, &cfg));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_BUSY, mdrv_dma_init(&other, &cfg));
    /* A further idle abort emits nothing (ABORTED never delivered twice). */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_abort(&d));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);

    /* The kept handle is reusable. */
    mdrv_test_cb_reset(&g_cb_ctx);
    g_cb_calls = 0U;
    MDRV_TEST_ASSERT_TRUE(
        mdrv_fake_dma_script_wait_event((uint32_t)cfg.ctrl, cfg.channel, 1U, MDRV_FAKE_DMA_EV_TC,
                                        1U));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                            mdrv_dma_start(&d, MDRV_DMA_MEM2PERIPH, buf, 0x100U, 8U));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_wait(&d, 20U));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_EVENT_COMPLETE, g_cb_ctx.last_event);

    /* Only a successful deinit releases the slot. */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&d));
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_owners[(uint32_t)cfg.ctrl][cfg.channel] == NULL);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_init(&other, &cfg));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&other));
}

/* REQ-ARCH-DRV-003 section 2.5.3, deinit path:
 * 1. deinit with EN stuck returns TIMEOUT, emits no ABORTED, keeps busy and
 *    the owner slot claimed (handle not cleared);
 * 2. deinit retry after EN clears emits ABORTED exactly once, releases the
 *    slot and clears the handle (idempotent afterwards). */
static void test_dma_stop_timeout_deinit_retry(void) {
    static mdrv_dma_t d;
    static mdrv_dma_t other;
    static MDRV_DMA_BUFFER uint8_t buf[32];
    mdrv_dma_config_t cfg = valid_cfg(false);
    static mdrv_fake_dma_stats_t st;

    reset_fixture();
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_init(&d, &cfg));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                            mdrv_dma_start(&d, MDRV_DMA_MEM2PERIPH, buf, 0x100U, 8U));
    mdrv_fake_dma_set_en_stuck((uint32_t)cfg.ctrl, cfg.channel, true);

    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_TIMEOUT, mdrv_dma_deinit(&d));
    MDRV_TEST_ASSERT_EQ_U32(0U, g_cb_calls);
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_is_busy(&d));
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_owners[(uint32_t)cfg.ctrl][cfg.channel] == &d);
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_get_slot_stats((uint32_t)cfg.ctrl, cfg.channel, &st));
    MDRV_TEST_ASSERT_TRUE(st.active);
    MDRV_TEST_ASSERT_EQ_U32(0U, st.deinit_calls);
    /* The handle is still initialised: a start reports BUSY, and a new handle
     * on the same channel reports BUSY (claim retained). */
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_BUSY,
                            mdrv_dma_start(&d, MDRV_DMA_MEM2PERIPH, buf, 0x100U, 8U));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_BUSY, mdrv_dma_init(&other, &cfg));
    /* Waiting still times out without calling the callback. */
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_TIMEOUT, mdrv_dma_wait(&d, 3U));
    MDRV_TEST_ASSERT_EQ_U32(0U, g_cb_calls);

    /* EN clears: the deinit retry emits ABORTED once and releases everything. */
    mdrv_fake_dma_set_en_stuck((uint32_t)cfg.ctrl, cfg.channel, false);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&d));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_EVENT_ABORTED, g_cb_ctx.last_event);
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ABORTED, g_cb_ctx.last_status);
    MDRV_TEST_ASSERT_FALSE(g_cb_ctx.last_in_isr);
    MDRV_TEST_ASSERT_FALSE(mdrv_dma_is_busy(&d));
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_owners[(uint32_t)cfg.ctrl][cfg.channel] == NULL);
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_get_slot_stats((uint32_t)cfg.ctrl, cfg.channel, &st));
    MDRV_TEST_ASSERT_FALSE(st.active);
    MDRV_TEST_ASSERT_EQ_U32(1U, st.deinit_calls);
    /* The handle is cleared: a start now reports STATE, deinit is idempotent
     * and delivers no second callback. */
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_STATE,
                            mdrv_dma_start(&d, MDRV_DMA_MEM2PERIPH, buf, 0x100U, 8U));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&d));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_cb_calls);
    /* Slot is free for a new owner. */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_init(&other, &cfg));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&other));
}

/* A stuck stop on a second handle must not release the first handle's claim,
 * and the timed-out deinit must not call the port deinit (clock/claim kept)
 * until the retry observes EN=0. Also covers start_with_cb ctx retention. */
static void test_dma_stop_timeout_owner_claim_and_xfer_ctx(void) {
    static mdrv_dma_t d;
    static mdrv_dma_t peer;
    static MDRV_DMA_BUFFER uint8_t buf[32];
    mdrv_dma_config_t cfg = valid_cfg(false);
    mdrv_dma_config_t pcfg = peer_cfg(false);
    static mdrv_fake_dma_stats_t st;

    reset_fixture();
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_init(&d, &cfg));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_init(&peer, &pcfg));
    mdrv_dma_transfer_t tr = {MDRV_DMA_PERIPH2MEM, buf, 0x100U, 4U, dma_xfer_cb, &g_xfer_ctx};
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_start_with_cb(&d, &tr));
    mdrv_fake_dma_set_en_stuck((uint32_t)cfg.ctrl, cfg.channel, true);

    /* Timed-out deinit keeps this handle's claim; the peer on the same
     * controller is unaffected and stays claimed too. */
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_TIMEOUT, mdrv_dma_deinit(&d));
    MDRV_TEST_ASSERT_EQ_U32(0U, g_xfer_calls);
    MDRV_TEST_ASSERT_EQ_U32(0U, g_cb_calls);
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_owners[(uint32_t)cfg.ctrl][cfg.channel] == &d);
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_owners[(uint32_t)pcfg.ctrl][pcfg.channel] == &peer);
    mdrv_fake_dma_get_stats(&st);
    MDRV_TEST_ASSERT_EQ_U32(0U, st.deinit_calls);

    /* EN clears: deinit retry emits ABORTED to the per-transfer callback once
     * with its context, releases only d's slot, and leaves the peer claimed. */
    mdrv_fake_dma_set_en_stuck((uint32_t)cfg.ctrl, cfg.channel, false);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&d));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_xfer_calls);
    MDRV_TEST_ASSERT_EQ_U32(0U, g_cb_calls);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_EVENT_ABORTED, g_xfer_ctx.last_event);
    MDRV_TEST_ASSERT_TRUE(g_xfer_ctx.last_ctx == &g_xfer_ctx);
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_owners[(uint32_t)cfg.ctrl][cfg.channel] == NULL);
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_owners[(uint32_t)pcfg.ctrl][pcfg.channel] == &peer);
    mdrv_fake_dma_get_stats(&st);
    MDRV_TEST_ASSERT_EQ_U32(1U, st.deinit_calls);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&peer));
    mdrv_fake_dma_get_stats(&st);
    MDRV_TEST_ASSERT_EQ_U32(2U, st.deinit_calls);
}

/* Shared controller clock ownership: two owners on the same controller. The
 * port clock-release hook is called only when the last owner on that
 * controller is released (successful deinit or failed-init rollback), never
 * on abort, never while another owner remains, and never while hardware is
 * still initialised (fake contract diagnostic while_owned). */
static void test_dma_clock_release_two_owners(void) {
    static mdrv_dma_t d;
    static mdrv_dma_t peer;
    static mdrv_dma_t third;
    static MDRV_DMA_BUFFER uint8_t buf[32];
    mdrv_dma_config_t cfg = valid_cfg(false);
    mdrv_dma_config_t pcfg = peer_cfg(false);
    mdrv_dma_config_t tcfg = third_cfg();
    uint32_t ctrl_index = (uint32_t)cfg.ctrl;
    uint32_t last_index = 0xFFFFFFFFU;
    static mdrv_fake_dma_stats_t st;

    reset_fixture();
    mdrv_fake_dma_clear_clock_release_log();
    MDRV_TEST_ASSERT_TRUE(pcfg.ctrl == cfg.ctrl);
    MDRV_TEST_ASSERT_TRUE(tcfg.ctrl == cfg.ctrl);
    MDRV_TEST_ASSERT_TRUE(tcfg.channel != cfg.channel);
    MDRV_TEST_ASSERT_TRUE(tcfg.channel != pcfg.channel);

    /* Two owners on the same controller. */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_init(&d, &cfg));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_init(&peer, &pcfg));
    mdrv_fake_dma_get_stats(&st);
    MDRV_TEST_ASSERT_EQ_U32(0U, st.clock_release_calls);
    MDRV_TEST_ASSERT_FALSE(mdrv_fake_dma_get_last_clock_release(&last_index));
    MDRV_TEST_ASSERT_EQ_U32(0U, mdrv_fake_dma_get_clock_release_count(ctrl_index));

    /* A successful abort stops the transfer but never releases the clock. */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                            mdrv_dma_start(&d, MDRV_DMA_MEM2PERIPH, buf, 0x100U, 4U));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_abort(&d));
    mdrv_fake_dma_get_stats(&st);
    MDRV_TEST_ASSERT_EQ_U32(0U, st.clock_release_calls);
    MDRV_TEST_ASSERT_EQ_U32(0U, mdrv_fake_dma_get_clock_release_count(ctrl_index));

    /* A failed init while another owner exists rolls back only its own slot
     * and must not gate the shared clock. */
    mdrv_fake_dma_push_init_status(MDRV_ERR_TIMEOUT);
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_TIMEOUT, mdrv_dma_init(&third, &tcfg));
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_owners[ctrl_index][tcfg.channel] == NULL);
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_owners[ctrl_index][cfg.channel] == &d);
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_owners[ctrl_index][pcfg.channel] == &peer);
    mdrv_fake_dma_get_stats(&st);
    MDRV_TEST_ASSERT_EQ_U32(0U, st.clock_release_calls);
    MDRV_TEST_ASSERT_EQ_U32(0U, mdrv_fake_dma_get_clock_release_count(ctrl_index));

    /* Releasing the first owner keeps the clock: the peer still owns it. */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&d));
    mdrv_fake_dma_get_stats(&st);
    MDRV_TEST_ASSERT_EQ_U32(0U, st.clock_release_calls);
    MDRV_TEST_ASSERT_EQ_U32(0U, mdrv_fake_dma_get_clock_release_count(ctrl_index));
    MDRV_TEST_ASSERT_FALSE(mdrv_fake_dma_get_last_clock_release(&last_index));

    /* Releasing the last owner of the controller gates the clock exactly once
     * for that controller index, with no contract-violation diagnostics. */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(&peer));
    mdrv_fake_dma_get_stats(&st);
    MDRV_TEST_ASSERT_EQ_U32(1U, st.clock_release_calls);
    MDRV_TEST_ASSERT_EQ_U32(1U, mdrv_fake_dma_get_clock_release_count(ctrl_index));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_dma_get_last_clock_release(&last_index));
    MDRV_TEST_ASSERT_EQ_U32(ctrl_index, last_index);
    MDRV_TEST_ASSERT_EQ_U32(0U, st.clock_release_invalid_index_calls);
    MDRV_TEST_ASSERT_EQ_U32(0U, st.clock_release_while_owned_calls);

    /* A failed init that was the last (only) owner rolls back its own slot
     * and gates the clock once. */
    mdrv_fake_dma_clear_clock_release_log();
    mdrv_fake_dma_push_init_status(MDRV_ERR_TIMEOUT);
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_TIMEOUT, mdrv_dma_init(&d, &cfg));
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_owners[ctrl_index][cfg.channel] == NULL);
    mdrv_fake_dma_get_stats(&st);
    MDRV_TEST_ASSERT_EQ_U32(1U, st.clock_release_calls);
    MDRV_TEST_ASSERT_EQ_U32(1U, mdrv_fake_dma_get_clock_release_count(ctrl_index));
    MDRV_TEST_ASSERT_EQ_U32(0U, st.clock_release_while_owned_calls);
}

int main(void) {
    const mdrv_test_case_t cases[] = {
        {"dma_init_validate_claim_and_deinit", test_dma_init_validate_claim_and_deinit},
        {"dma_start_wait_complete_and_callbacks", test_dma_start_wait_complete_and_callbacks},
        {"dma_timeout_abort_and_dimension_checks", test_dma_timeout_abort_and_dimension_checks},
        {"dma_circular_rx_wrap_and_abort", test_dma_circular_rx_wrap_and_abort},
        {"dma_widths_cache_and_start_with_cb", test_dma_widths_cache_and_start_with_cb},
        {"dma_wait_forever_delayed_tc", test_dma_wait_forever_delayed_tc},
        {"dma_wait_bounded_then_late_tc", test_dma_wait_bounded_then_late_tc},
        {"dma_circular_init_deinit_reinit", test_dma_circular_init_deinit_reinit},
        {"dma_circular_rejects_mem2mem", test_dma_circular_rejects_mem2mem},
        {"dma_width32_prio_high_cache_lengths", test_dma_width32_prio_high_cache_lengths},
        {"dma_width16_all_priorities_cache_length", test_dma_width16_all_priorities_cache_length},
        {"dma_width_priority_buffer_bounds", test_dma_width_priority_buffer_bounds},
        {"dma_mem2mem_start_and_cache", test_dma_mem2mem_start_and_cache},
#if defined(MDRV_FAMILY_F4) && MDRV_FAMILY_F4
        {"dma_mem2mem_f4_dma1_unsupported", test_dma_mem2mem_f4_dma1_unsupported},
#endif
        {"dma_init_failure_rollback", test_dma_init_failure_rollback},
        {"dma_start_rejected_while_active_untouched",
         test_dma_start_rejected_while_active_untouched},
        {"dma_stop_timeout_abort_retry", test_dma_stop_timeout_abort_retry},
        {"dma_stop_timeout_deinit_retry", test_dma_stop_timeout_deinit_retry},
        {"dma_stop_timeout_owner_claim_and_xfer_ctx",
         test_dma_stop_timeout_owner_claim_and_xfer_ctx},
        {"dma_clock_release_two_owners", test_dma_clock_release_two_owners},
    };
    return mdrv_test_run_all(cases, sizeof(cases) / sizeof(cases[0]), "dma_core");
}
