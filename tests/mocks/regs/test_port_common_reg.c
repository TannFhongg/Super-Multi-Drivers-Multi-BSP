#include "cache.h"
#include "mdrv_host_hooks.h"
#include "mdrv_reg_shim.h"
#include "mdrv_test.h"
#include "nvic.h"
#include "reg.h"

#if !defined(MDRV_FAMILY_F1) || (MDRV_FAMILY_F1 != 1)
#error "mdrv_add_port_test(..., F1, ...) must define MDRV_FAMILY_F1=1"
#endif

#if !defined(MDRV_HOST_TEST) || (MDRV_HOST_TEST != 1)
#error "mdrv_add_port_test must define MDRV_HOST_TEST=1"
#endif

typedef struct {
    const volatile uint32_t *target_reg;
    uint32_t polls_before_ready;
    uint32_t ready_bits;
    uint32_t polls_seen;
} wait_read_ctx_t;

static uint32_t delayed_ready_read_hook(const volatile uint32_t *addr, uint32_t raw_val, void *ctx) {
    wait_read_ctx_t *w = (wait_read_ctx_t *)ctx;
    if ((w != NULL) && (addr == w->target_reg)) {
        w->polls_seen++;
        if ((w->polls_before_ready > 0U) && (w->polls_seen >= w->polls_before_ready)) {
            return raw_val | w->ready_bits;
        }
    }
    return raw_val;
}

static void test_nvic_wrappers_record_via_hooks(void) {
    mdrv_host_hook_stats_t stats;
    mdrv_host_hook_entry_t entry;

    mdrv_host_hooks_reset();
    nvic_set_priority_grouping(4U);
    nvic_set_priority(37U, 3U);
    nvic_clear_pending(37U);
    nvic_enable_irq(37U);
    nvic_disable_irq(37U);
    nvic_system_reset();

    mdrv_host_hooks_get_stats(&stats);
    MDRV_TEST_ASSERT_EQ_U32(6U, stats.total_count);
    MDRV_TEST_ASSERT_EQ_U32(1U, stats.nvic_set_priority_grouping_count);
    MDRV_TEST_ASSERT_EQ_U32(1U, stats.nvic_set_priority_count);
    MDRV_TEST_ASSERT_EQ_U32(1U, stats.nvic_clear_pending_count);
    MDRV_TEST_ASSERT_EQ_U32(1U, stats.nvic_enable_irq_count);
    MDRV_TEST_ASSERT_EQ_U32(1U, stats.nvic_disable_irq_count);
    MDRV_TEST_ASSERT_EQ_U32(1U, stats.nvic_system_reset_count);

    MDRV_TEST_ASSERT_TRUE(mdrv_host_hooks_log_get(1U, &entry));
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_HOST_HOOK_NVIC_SET_PRIORITY, (int32_t)entry.op);
    MDRV_TEST_ASSERT_EQ_U32(37U, entry.irqn);
    MDRV_TEST_ASSERT_EQ_U32(3U, (uint32_t)entry.priority);
}

static void test_cache_wrappers_null_zero_and_ranges(void) {
    static const uint8_t tx_buf[32] = {0U};
    static uint8_t rx_buf[64] = {0U};
    mdrv_host_hook_stats_t stats;
    mdrv_host_hook_entry_t entry;

    mdrv_host_hooks_reset();

    /* cache.h defines NULL and len == 0 as no-ops before dispatching host hooks */
    cache_dcache_clean(NULL, 32U);
    cache_dcache_clean(tx_buf, 0U);
    cache_dcache_invalidate(NULL, 32U);
    cache_dcache_invalidate(rx_buf, 0U);
    cache_dcache_clean_invalidate(NULL, 16U);
    cache_dcache_clean_invalidate(tx_buf, 0U);
    MDRV_TEST_ASSERT_EQ_U32(0U, mdrv_host_hooks_total_count());

    cache_dcache_clean(tx_buf, sizeof(tx_buf));
    cache_dcache_invalidate(&rx_buf[16], 24U);
    cache_dcache_clean_invalidate(&rx_buf[4], 12U);

    mdrv_host_hooks_get_stats(&stats);
    MDRV_TEST_ASSERT_EQ_U32(3U, stats.total_count);
    MDRV_TEST_ASSERT_EQ_U32(1U, stats.cache_clean_count);
    MDRV_TEST_ASSERT_EQ_U32(1U, stats.cache_invalidate_count);
    MDRV_TEST_ASSERT_EQ_U32(1U, stats.cache_clean_invalidate_count);

    MDRV_TEST_ASSERT_TRUE(mdrv_host_hooks_log_get(0U, &entry));
    MDRV_TEST_ASSERT_TRUE(entry.cache_addr == (uintptr_t)tx_buf);
    MDRV_TEST_ASSERT_EQ_SIZE(sizeof(tx_buf), entry.cache_len);

    MDRV_TEST_ASSERT_TRUE(mdrv_host_hooks_log_get(1U, &entry));
    MDRV_TEST_ASSERT_TRUE(entry.cache_addr == (uintptr_t)&rx_buf[16]);
    MDRV_TEST_ASSERT_EQ_SIZE(24U, entry.cache_len);

    MDRV_TEST_ASSERT_TRUE(mdrv_host_hooks_last_cache_call(&entry));
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_HOST_HOOK_CACHE_CLEAN_INVALIDATE, (int32_t)entry.op);
    MDRV_TEST_ASSERT_TRUE(entry.cache_addr == (uintptr_t)&rx_buf[4]);
    MDRV_TEST_ASSERT_EQ_SIZE(12U, entry.cache_len);
}

static void test_reg_masked_set_clear_and_shim_log(void) {
    volatile uint32_t regs[3] = {0U, 0x000000F5U, 0xA500125AU};
    mdrv_reg_log_entry_t log_entry;

    mdrv_reg_shim_reset();

    reg_write32(&regs[0], 0x11223344U);
    MDRV_TEST_ASSERT_EQ_U32(0x11223344U, reg_read32(&regs[0]));

    /* Overlapping bits between clear_mask and set_mask: set wins per reg_rmw32 contract */
    reg_rmw32(&regs[1], 0x0000000FU, 0x0000000AU);
    MDRV_TEST_ASSERT_EQ_U32(0x000000FAU, regs[1]);

    reg_set_bits32(&regs[1], 0x00000101U);
    MDRV_TEST_ASSERT_EQ_U32(0x000001FBU, regs[1]);
    reg_clear_bits32(&regs[1], 0x000000F0U);
    MDRV_TEST_ASSERT_EQ_U32(0x0000010BU, regs[1]);

    /* Masked write modifies only mask bits (value bits outside mask must be ignored) */
    reg_write_masked32(&regs[2], 0x00FF0000U, 0xFFFFABCDU);
    MDRV_TEST_ASSERT_EQ_U32(0xA5FF125AU, regs[2]);
    MDRV_TEST_ASSERT_EQ_U32(0x00FF0000U, reg_read_masked32(&regs[2], 0x00FF0000U));
    MDRV_TEST_ASSERT_EQ_U32(0x00001200U, reg_read_masked32(&regs[2], 0x0000FF00U));

    MDRV_TEST_ASSERT_TRUE(mdrv_reg_shim_log_get(3U, &log_entry));
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_REG_OP_RMW, (int32_t)log_entry.op);
    MDRV_TEST_ASSERT_EQ_U32(0U, log_entry.clear_mask);
    MDRV_TEST_ASSERT_EQ_U32(0x00000101U, log_entry.set_mask);

    MDRV_TEST_ASSERT_TRUE(mdrv_reg_shim_log_get(5U, &log_entry));
    MDRV_TEST_ASSERT_EQ_U32(0x00FF0000U, log_entry.clear_mask);
    MDRV_TEST_ASSERT_EQ_U32(0x00FF0000U, log_entry.set_mask);
}

static void test_reg_wait_bits_timeout_zero_null_and_rollover(void) {
    volatile uint32_t sr = 0x80U;
    wait_read_ctx_t ctx;

    /* 1. Immediate match with zero timeout and NULL tick_fn succeeds on single read */
    mdrv_reg_shim_reset();
    MDRV_TEST_ASSERT_EQ_U32(1U, (uint32_t)reg_wait_bits32(&sr, 0x80U, 0x80U, 0U, NULL));
    MDRV_TEST_ASSERT_EQ_SIZE(1U, mdrv_reg_shim_log_count());

    /* 2. Zero timeout miss performs exactly one read and returns 0 */
    sr = 0x00U;
    mdrv_reg_shim_reset();
    mdrv_test_tick_reset(10U);
    mdrv_test_tick_set_auto_step_ms(1U);
    MDRV_TEST_ASSERT_EQ_U32(0U, (uint32_t)reg_wait_bits32(&sr, 0x80U, 0x80U, 0U, mdrv_test_tick_poll_ms));
    MDRV_TEST_ASSERT_EQ_SIZE(1U, mdrv_reg_shim_log_count());
    MDRV_TEST_ASSERT_EQ_U32(12U, mdrv_test_tick_get_ms());

    /* 3. NULL tick_fn miss performs one read even when timeout_ms > 0 */
    mdrv_reg_shim_reset();
    MDRV_TEST_ASSERT_EQ_U32(0U, (uint32_t)reg_wait_bits32(&sr, 0x80U, 0x80U, 100U, NULL));
    MDRV_TEST_ASSERT_EQ_SIZE(1U, mdrv_reg_shim_log_count());

    /* 4. Delayed match succeeds before timeout across UINT32_MAX rollover */
    mdrv_reg_shim_reset();
    ctx.target_reg = &sr;
    ctx.polls_before_ready = 3U;
    ctx.ready_bits = 0x40U;
    ctx.polls_seen = 0U;
    mdrv_reg_shim_set_hooks(delayed_ready_read_hook, NULL, &ctx);
    mdrv_test_tick_reset(UINT32_MAX - 1U);
    mdrv_test_tick_set_auto_step_ms(1U);
    MDRV_TEST_ASSERT_EQ_U32(1U, (uint32_t)reg_wait_bits32(&sr, 0x40U, 0x40U, 4U, mdrv_test_tick_poll_ms));
    MDRV_TEST_ASSERT_EQ_U32(3U, ctx.polls_seen);
    MDRV_TEST_ASSERT_EQ_SIZE(3U, mdrv_reg_shim_log_count());
    MDRV_TEST_ASSERT_EQ_U32(1U, mdrv_test_tick_get_ms());

    /* 5. Timeout expires cleanly across UINT32_MAX rollover at elapsed == timeout_ms */
    mdrv_reg_shim_reset();
    mdrv_test_tick_reset(UINT32_MAX - 1U);
    mdrv_test_tick_set_auto_step_ms(1U);
    MDRV_TEST_ASSERT_EQ_U32(0U, (uint32_t)reg_wait_bits32(&sr, 0x40U, 0x40U, 4U, mdrv_test_tick_poll_ms));
    MDRV_TEST_ASSERT_EQ_SIZE(4U, mdrv_reg_shim_log_count());
    MDRV_TEST_ASSERT_EQ_U32(3U, mdrv_test_tick_get_ms());
}

int main(void) {
    const mdrv_test_case_t cases[] = {
        {"nvic_wrappers_record_via_hooks", test_nvic_wrappers_record_via_hooks},
        {"cache_wrappers_null_zero_and_ranges", test_cache_wrappers_null_zero_and_ranges},
        {"reg_masked_set_clear_and_shim_log", test_reg_masked_set_clear_and_shim_log},
        {"reg_wait_bits_timeout_zero_null_and_rollover",
         test_reg_wait_bits_timeout_zero_null_and_rollover},
    };
    return mdrv_test_run_all(cases, sizeof(cases) / sizeof(cases[0]), "port_common_reg_c11");
}
