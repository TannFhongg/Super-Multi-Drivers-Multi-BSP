#include "core/crit.h"
#include "core/timeout.h"
#include "mdrv_test.h"

static void test_crit_single_and_nested_nesting(void) {
    MDRV_TEST_ASSERT_FALSE(mdrv_test_crit_is_active());
    MDRV_TEST_ASSERT_EQ_U32(0U, mdrv_test_crit_depth());
    MDRV_TEST_ASSERT_EQ_U32(0U, mdrv_test_crit_max_depth());
    MDRV_TEST_ASSERT_EQ_U32(0U, mdrv_test_crit_underflows());

    mdrv_crit_key_t k1 = mdrv_crit_lock();
    MDRV_TEST_ASSERT_TRUE(mdrv_test_crit_is_active());
    MDRV_TEST_ASSERT_EQ_U32(1U, mdrv_test_crit_depth());

    mdrv_crit_key_t k2 = mdrv_crit_lock();
    MDRV_TEST_ASSERT_TRUE(k1 != k2);
    MDRV_TEST_ASSERT_EQ_U32(2U, mdrv_test_crit_depth());

    mdrv_crit_key_t k3 = mdrv_crit_lock();
    MDRV_TEST_ASSERT_TRUE(k2 != k3);
    MDRV_TEST_ASSERT_EQ_U32(3U, mdrv_test_crit_depth());
    MDRV_TEST_ASSERT_EQ_U32(3U, mdrv_test_crit_max_depth());

    mdrv_crit_unlock(k3);
    MDRV_TEST_ASSERT_EQ_U32(2U, mdrv_test_crit_depth());
    mdrv_crit_unlock(k2);
    MDRV_TEST_ASSERT_EQ_U32(1U, mdrv_test_crit_depth());
    mdrv_crit_unlock(k1);

    MDRV_TEST_ASSERT_FALSE(mdrv_test_crit_is_active());
    MDRV_TEST_ASSERT_EQ_U32(0U, mdrv_test_crit_depth());
    MDRV_TEST_ASSERT_EQ_U32(3U, mdrv_test_crit_max_depth());
    MDRV_TEST_ASSERT_EQ_U32(0U, mdrv_test_crit_underflows());
}

static void test_crit_underflow_and_key_mismatch_detected(void) {
    /* Unlock without prior lock increments underflows */
    mdrv_crit_unlock(0U);
    MDRV_TEST_ASSERT_EQ_U32(1U, mdrv_test_crit_underflows());
    MDRV_TEST_ASSERT_EQ_U32(0U, mdrv_test_crit_depth());

    /* Wrong LIFO key or garbage key increments underflows */
    mdrv_crit_key_t k1 = mdrv_crit_lock();
    mdrv_crit_key_t k2 = mdrv_crit_lock();
    mdrv_crit_unlock(k1);
    MDRV_TEST_ASSERT_EQ_U32(2U, mdrv_test_crit_underflows());
    mdrv_crit_unlock(k2 ^ 0x00FFU);
    MDRV_TEST_ASSERT_EQ_U32(3U, mdrv_test_crit_underflows());

    /* Reset test crit state cleanly before test runner post-condition check */
    mdrv_test_crit_reset();
    MDRV_TEST_ASSERT_EQ_U32(0U, mdrv_test_crit_depth());
    MDRV_TEST_ASSERT_EQ_U32(0U, mdrv_test_crit_underflows());
}

static void test_tick_now_ms_drives_timeout_across_wrap(void) {
    mdrv_test_tick_reset(0xFFFFFFFAU);
    mdrv_test_tick_set_auto_step_ms(2U);

    uint32_t start = mdrv_tick_now_ms();
    MDRV_TEST_ASSERT_EQ_U32(0xFFFFFFFAU, start);
    mdrv_timeout_t deadline = mdrv_timeout_start(start, 8U);
    MDRV_TEST_ASSERT_EQ_U32(0x00000002U, deadline);

    uint32_t polls = 0U;
    uint32_t now = start;
    while (!mdrv_timeout_expired(now, deadline)) {
        now = mdrv_tick_now_ms();
        polls++;
        MDRV_TEST_ASSERT_TRUE(polls <= 8U);
    }

    MDRV_TEST_ASSERT_EQ_U32(4U, polls);
    MDRV_TEST_ASSERT_EQ_U32(0x00000002U, now);
    MDRV_TEST_ASSERT_EQ_U32(0U, mdrv_timeout_remaining(now, deadline));
}

int main(void) {
    const mdrv_test_case_t cases[] = {
        {"crit_single_and_nested_nesting", test_crit_single_and_nested_nesting},
        {"crit_underflow_and_key_mismatch_detected", test_crit_underflow_and_key_mismatch_detected},
        {"tick_now_ms_drives_timeout_across_wrap", test_tick_now_ms_drives_timeout_across_wrap},
    };
    return mdrv_test_run_all(cases, sizeof(cases) / sizeof(cases[0]), "core_crit_tick_c11");
}
