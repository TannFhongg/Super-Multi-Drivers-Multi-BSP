#include "mdrv_host_hooks.h"
#include "mdrv_reg_shim.h"
#include "mdrv_test.h"

static void test_hooks_reset_starts_clean(void) {
    static const uint8_t probe_buf[8] = {0U};
    mdrv_host_hook_stats_t stats;
    mdrv_host_hook_entry_t entry;

    mdrv_host_hooks_reset();
    MDRV_TEST_ASSERT_EQ_U32(0U, mdrv_host_hooks_total_count());
    mdrv_host_nvic_enable_irq(7U);
    mdrv_host_cache_clean(probe_buf, sizeof(probe_buf));
    MDRV_TEST_ASSERT_EQ_U32(2U, mdrv_host_hooks_total_count());

    mdrv_host_hooks_reset();
    mdrv_host_hooks_get_stats(&stats);

    MDRV_TEST_ASSERT_EQ_U32(0U, stats.total_count);
    MDRV_TEST_ASSERT_EQ_U32(0U, stats.nvic_enable_irq_count);
    MDRV_TEST_ASSERT_EQ_U32(0U, stats.cache_clean_count);
    MDRV_TEST_ASSERT_FALSE(stats.has_last_call);
    MDRV_TEST_ASSERT_FALSE(stats.has_last_nvic_call);
    MDRV_TEST_ASSERT_FALSE(stats.has_last_cache_call);
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_host_hooks_log_count());
    MDRV_TEST_ASSERT_FALSE(mdrv_host_hooks_log_overflowed());
    MDRV_TEST_ASSERT_FALSE(mdrv_host_hooks_last_call(&entry));
    MDRV_TEST_ASSERT_FALSE(mdrv_host_hooks_last_nvic_call(&entry));
    MDRV_TEST_ASSERT_FALSE(mdrv_host_hooks_last_cache_call(&entry));
    MDRV_TEST_ASSERT_FALSE(mdrv_host_hooks_log_get(0U, &entry));
}

static void test_nvic_and_cache_recording_order_and_ranges(void) {
    static const uint8_t tx_buf[32] = {0U};
    static uint8_t rx_buf[64] = {0U};
    mdrv_host_hook_stats_t stats;
    mdrv_host_hook_entry_t entry;

    mdrv_host_hooks_reset();

    mdrv_host_nvic_set_priority_grouping(5U);
    mdrv_host_nvic_set_priority(37U, 6U);
    mdrv_host_nvic_clear_pending(37U);
    mdrv_host_nvic_enable_irq(37U);
    mdrv_host_cache_clean(tx_buf, sizeof(tx_buf));
    mdrv_host_nvic_disable_irq(37U);
    mdrv_host_cache_invalidate(&rx_buf[8], 24U);
    mdrv_host_cache_clean_invalidate(&rx_buf[0], 16U);
    mdrv_host_nvic_system_reset();

    mdrv_host_hooks_get_stats(&stats);
    MDRV_TEST_ASSERT_EQ_U32(9U, stats.total_count);
    MDRV_TEST_ASSERT_EQ_U32(1U, stats.nvic_set_priority_grouping_count);
    MDRV_TEST_ASSERT_EQ_U32(1U, stats.nvic_set_priority_count);
    MDRV_TEST_ASSERT_EQ_U32(1U, stats.nvic_clear_pending_count);
    MDRV_TEST_ASSERT_EQ_U32(1U, stats.nvic_enable_irq_count);
    MDRV_TEST_ASSERT_EQ_U32(1U, stats.cache_clean_count);
    MDRV_TEST_ASSERT_EQ_U32(1U, stats.nvic_disable_irq_count);
    MDRV_TEST_ASSERT_EQ_U32(1U, stats.cache_invalidate_count);
    MDRV_TEST_ASSERT_EQ_U32(1U, stats.cache_clean_invalidate_count);
    MDRV_TEST_ASSERT_EQ_U32(1U, stats.nvic_system_reset_count);
    MDRV_TEST_ASSERT_EQ_SIZE(9U, mdrv_host_hooks_log_count());
    MDRV_TEST_ASSERT_FALSE(mdrv_host_hooks_log_overflowed());

    MDRV_TEST_ASSERT_TRUE(stats.has_last_call);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_HOST_HOOK_NVIC_SYSTEM_RESET, (int32_t)stats.last_call.op);
    MDRV_TEST_ASSERT_TRUE(stats.has_last_nvic_call);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_HOST_HOOK_NVIC_SYSTEM_RESET,
                            (int32_t)stats.last_nvic_call.op);
    MDRV_TEST_ASSERT_TRUE(stats.has_last_cache_call);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_HOST_HOOK_CACHE_CLEAN_INVALIDATE,
                            (int32_t)stats.last_cache_call.op);
    MDRV_TEST_ASSERT_TRUE(stats.last_cache_call.cache_addr == (uintptr_t)&rx_buf[0]);
    MDRV_TEST_ASSERT_EQ_SIZE(16U, stats.last_cache_call.cache_len);

    MDRV_TEST_ASSERT_TRUE(mdrv_host_hooks_log_get(0U, &entry));
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_HOST_HOOK_NVIC_SET_PRIORITY_GROUPING, (int32_t)entry.op);
    MDRV_TEST_ASSERT_EQ_U32(5U, entry.priority_group);

    MDRV_TEST_ASSERT_TRUE(mdrv_host_hooks_log_get(1U, &entry));
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_HOST_HOOK_NVIC_SET_PRIORITY, (int32_t)entry.op);
    MDRV_TEST_ASSERT_EQ_U32(37U, entry.irqn);
    MDRV_TEST_ASSERT_EQ_U32(6U, (uint32_t)entry.priority);

    MDRV_TEST_ASSERT_TRUE(mdrv_host_hooks_log_get(4U, &entry));
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_HOST_HOOK_CACHE_CLEAN, (int32_t)entry.op);
    MDRV_TEST_ASSERT_TRUE(entry.cache_addr == (uintptr_t)tx_buf);
    MDRV_TEST_ASSERT_EQ_SIZE(sizeof(tx_buf), entry.cache_len);

    MDRV_TEST_ASSERT_TRUE(mdrv_host_hooks_log_get(6U, &entry));
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_HOST_HOOK_CACHE_INVALIDATE, (int32_t)entry.op);
    MDRV_TEST_ASSERT_TRUE(entry.cache_addr == (uintptr_t)&rx_buf[8]);
    MDRV_TEST_ASSERT_EQ_SIZE(24U, entry.cache_len);
}

static void test_hooks_log_capacity_and_direct_zero_cache(void) {
    mdrv_host_hook_entry_t entry;

    mdrv_host_hooks_reset();
    for (uint32_t i = 0U; i < (uint32_t)MDRV_HOST_HOOKS_LOG_CAP + 4U; i++) {
        mdrv_host_nvic_enable_irq(i);
    }

    MDRV_TEST_ASSERT_TRUE(mdrv_host_hooks_log_overflowed());
    MDRV_TEST_ASSERT_EQ_SIZE((size_t)MDRV_HOST_HOOKS_LOG_CAP, mdrv_host_hooks_log_count());
    MDRV_TEST_ASSERT_EQ_U32((uint32_t)MDRV_HOST_HOOKS_LOG_CAP + 4U,
                            mdrv_host_hooks_op_count(MDRV_HOST_HOOK_NVIC_ENABLE_IRQ));
    MDRV_TEST_ASSERT_TRUE(mdrv_host_hooks_last_nvic_call(&entry));
    MDRV_TEST_ASSERT_EQ_U32((uint32_t)MDRV_HOST_HOOKS_LOG_CAP + 3U, entry.irqn);

    mdrv_host_hooks_reset();
    mdrv_host_cache_clean(NULL, 0U);
    MDRV_TEST_ASSERT_EQ_U32(1U, mdrv_host_hooks_op_count(MDRV_HOST_HOOK_CACHE_CLEAN));
    MDRV_TEST_ASSERT_TRUE(mdrv_host_hooks_last_cache_call(&entry));
    MDRV_TEST_ASSERT_TRUE(entry.cache_addr == (uintptr_t)0U);
    MDRV_TEST_ASSERT_EQ_SIZE(0U, entry.cache_len);
}

static void test_shim_masked_ops_and_tick_rollover_model(void) {
    volatile uint32_t reg_word = 0xAA0055FFU;
    mdrv_reg_log_entry_t log_entry;

    mdrv_reg_shim_reset();
    mdrv_reg_shim_rmw32(&reg_word, 0x00FF00FFU, 0x00120034U);
    MDRV_TEST_ASSERT_EQ_U32(0xAA125534U, mdrv_reg_shim_read32(&reg_word));
    MDRV_TEST_ASSERT_TRUE(mdrv_reg_shim_log_get(0U, &log_entry));
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_REG_OP_RMW, (int32_t)log_entry.op);
    MDRV_TEST_ASSERT_EQ_U32(0x00FF00FFU, log_entry.clear_mask);
    MDRV_TEST_ASSERT_EQ_U32(0x00120034U, log_entry.set_mask);

    /* Unsigned subtraction across UINT32_MAX rollover */
    mdrv_test_tick_reset(UINT32_MAX - 1U);
    mdrv_test_tick_set_auto_step_ms(1U);
    uint32_t start = mdrv_test_tick_poll_ms();
    uint32_t t1 = mdrv_test_tick_poll_ms();
    uint32_t t2 = mdrv_test_tick_poll_ms();
    uint32_t t3 = mdrv_test_tick_poll_ms();
    MDRV_TEST_ASSERT_EQ_U32(UINT32_MAX - 1U, start);
    MDRV_TEST_ASSERT_EQ_U32(UINT32_MAX, t1);
    MDRV_TEST_ASSERT_EQ_U32(0U, t2);
    MDRV_TEST_ASSERT_EQ_U32(1U, t3);
    MDRV_TEST_ASSERT_EQ_U32(3U, (uint32_t)(t3 - start));
}

int main(void) {
    const mdrv_test_case_t cases[] = {
        {"hooks_reset_starts_clean", test_hooks_reset_starts_clean},
        {"nvic_and_cache_recording_order_and_ranges", test_nvic_and_cache_recording_order_and_ranges},
        {"hooks_log_capacity_and_direct_zero_cache", test_hooks_log_capacity_and_direct_zero_cache},
        {"shim_masked_ops_and_tick_rollover_model", test_shim_masked_ops_and_tick_rollover_model},
    };
    return mdrv_test_run_all(cases, sizeof(cases) / sizeof(cases[0]), "host_hooks_c11");
}
