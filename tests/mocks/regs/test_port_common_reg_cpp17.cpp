#include <cstdint>

extern "C" {
#include "cache.h"
#include "mdrv_host_hooks.h"
#include "mdrv_reg_shim.h"
#include "mdrv_test.h"
#include "nvic.h"
#include "reg.h"
}

#if !defined(MDRV_FAMILY_F1) || (MDRV_FAMILY_F1 != 1)
#error "mdrv_add_port_test(..., F1, ...) must define MDRV_FAMILY_F1=1"
#endif

#if !defined(MDRV_HOST_TEST) || (MDRV_HOST_TEST != 1)
#error "mdrv_add_port_test must define MDRV_HOST_TEST=1"
#endif

namespace {

void test_cpp17_port_common_interop(void) {
    static const uint8_t tx_buf[16] = {0U};
    volatile uint32_t reg_val = 0x00FF0001U;
    mdrv_host_hook_entry_t entry{};

    mdrv_reg_shim_reset();
    mdrv_host_hooks_reset();

    reg_write_masked32(&reg_val, 0x0000FF00U, 0x0000A500U);
    MDRV_TEST_ASSERT_EQ_U32(0x00FFA501U, reg_read32(&reg_val));
    MDRV_TEST_ASSERT_EQ_U32(0x0000A500U, reg_read_masked32(&reg_val, 0x0000FF00U));

    mdrv_test_tick_reset(UINT32_MAX - 1U);
    mdrv_test_tick_set_auto_step_ms(1U);
    MDRV_TEST_ASSERT_EQ_U32(
        0U, static_cast<uint32_t>(reg_wait_bits32(&reg_val, 0x80000000U, 0x80000000U, 3U,
                                                  mdrv_test_tick_poll_ms)));

    nvic_enable_irq(38U);
    cache_dcache_clean(nullptr, 8U);
    cache_dcache_clean(tx_buf, sizeof(tx_buf));

    MDRV_TEST_ASSERT_EQ_U32(2U, mdrv_host_hooks_total_count());
    MDRV_TEST_ASSERT_TRUE(mdrv_host_hooks_last_cache_call(&entry));
    MDRV_TEST_ASSERT_TRUE(entry.cache_addr == reinterpret_cast<uintptr_t>(tx_buf));
    MDRV_TEST_ASSERT_EQ_SIZE(sizeof(tx_buf), entry.cache_len);
}

}  // namespace

int main() {
    const mdrv_test_case_t cases[] = {
        {"cpp17_port_common_interop", test_cpp17_port_common_interop},
    };
    return mdrv_test_run_all(cases, sizeof(cases) / sizeof(cases[0]), "port_common_reg_cpp17");
}
