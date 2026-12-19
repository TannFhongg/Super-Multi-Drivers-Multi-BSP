#include "mdrv_host_hooks.h"
#include "mdrv_reg_shim.h"
#include "mdrv_test.h"

namespace {

void test_cpp17_hooks_and_counters(void) {
    static const uint8_t dma_tx[16] = {0U};
    static uint8_t dma_rx[16] = {0U};
    mdrv_host_hook_stats_t stats{};
    mdrv_host_hook_entry_t entry{};

    mdrv_host_hooks_reset();
    mdrv_host_cache_clean(dma_tx, sizeof(dma_tx));
    mdrv_host_nvic_enable_irq(12U);
    mdrv_host_cache_invalidate(dma_rx, sizeof(dma_rx));

    mdrv_host_hooks_get_stats(&stats);
    MDRV_TEST_ASSERT_EQ_U32(3U, stats.total_count);
    MDRV_TEST_ASSERT_EQ_U32(1U, stats.cache_clean_count);
    MDRV_TEST_ASSERT_EQ_U32(1U, stats.nvic_enable_irq_count);
    MDRV_TEST_ASSERT_EQ_U32(1U, stats.cache_invalidate_count);

    MDRV_TEST_ASSERT_TRUE(mdrv_host_hooks_log_get(0U, &entry));
    MDRV_TEST_ASSERT_EQ_I32(static_cast<int32_t>(MDRV_HOST_HOOK_CACHE_CLEAN),
                            static_cast<int32_t>(entry.op));
    MDRV_TEST_ASSERT_TRUE(entry.cache_addr == reinterpret_cast<uintptr_t>(dma_tx));
    MDRV_TEST_ASSERT_EQ_SIZE(sizeof(dma_tx), entry.cache_len);

    MDRV_TEST_ASSERT_TRUE(mdrv_host_hooks_last_cache_call(&entry));
    MDRV_TEST_ASSERT_TRUE(entry.cache_addr == reinterpret_cast<uintptr_t>(dma_rx));
    MDRV_TEST_ASSERT_EQ_SIZE(sizeof(dma_rx), entry.cache_len);
}

}  // namespace

int main() {
    const mdrv_test_case_t cases[] = {
        {"cpp17_hooks_and_counters", test_cpp17_hooks_and_counters},
    };
    return mdrv_test_run_all(cases, sizeof(cases) / sizeof(cases[0]), "host_hooks_cpp17");
}
