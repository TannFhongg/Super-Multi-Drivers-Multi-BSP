#include "core/timeout.h"
#include "mdrv/types.h"
#include "mdrv_test.h"

static void test_timeout_normal_progression(void) {
    mdrv_timeout_t deadline = mdrv_timeout_start(1000U, 250U);

    MDRV_TEST_ASSERT_EQ_U32(1250U, deadline);
    MDRV_TEST_ASSERT_FALSE(mdrv_timeout_expired(1000U, deadline));
    MDRV_TEST_ASSERT_EQ_U32(250U, mdrv_timeout_remaining(1000U, deadline));

    MDRV_TEST_ASSERT_FALSE(mdrv_timeout_expired(1249U, deadline));
    MDRV_TEST_ASSERT_EQ_U32(1U, mdrv_timeout_remaining(1249U, deadline));

    MDRV_TEST_ASSERT_TRUE(mdrv_timeout_expired(1250U, deadline));
    MDRV_TEST_ASSERT_EQ_U32(0U, mdrv_timeout_remaining(1250U, deadline));

    MDRV_TEST_ASSERT_TRUE(mdrv_timeout_expired(1500U, deadline));
    MDRV_TEST_ASSERT_EQ_U32(0U, mdrv_timeout_remaining(1500U, deadline));
}

static void test_timeout_wraparound_across_u32_max(void) {
    const uint32_t start = 0xFFFFFFF0U;
    mdrv_timeout_t deadline = mdrv_timeout_start(start, 32U);

    MDRV_TEST_ASSERT_EQ_U32(0x00000010U, deadline);

    MDRV_TEST_ASSERT_FALSE(mdrv_timeout_expired(0xFFFFFFF0U, deadline));
    MDRV_TEST_ASSERT_EQ_U32(32U, mdrv_timeout_remaining(0xFFFFFFF0U, deadline));

    MDRV_TEST_ASSERT_FALSE(mdrv_timeout_expired(0xFFFFFFFFU, deadline));
    MDRV_TEST_ASSERT_EQ_U32(17U, mdrv_timeout_remaining(0xFFFFFFFFU, deadline));

    MDRV_TEST_ASSERT_FALSE(mdrv_timeout_expired(0x00000000U, deadline));
    MDRV_TEST_ASSERT_EQ_U32(16U, mdrv_timeout_remaining(0x00000000U, deadline));

    MDRV_TEST_ASSERT_FALSE(mdrv_timeout_expired(0x0000000FU, deadline));
    MDRV_TEST_ASSERT_EQ_U32(1U, mdrv_timeout_remaining(0x0000000FU, deadline));

    MDRV_TEST_ASSERT_TRUE(mdrv_timeout_expired(0x00000010U, deadline));
    MDRV_TEST_ASSERT_EQ_U32(0U, mdrv_timeout_remaining(0x00000010U, deadline));

    MDRV_TEST_ASSERT_TRUE(mdrv_timeout_expired(0x00000050U, deadline));
    MDRV_TEST_ASSERT_EQ_U32(0U, mdrv_timeout_remaining(0x00000050U, deadline));

    /* Exact landing on zero across rollover */
    mdrv_timeout_t zero_deadline = mdrv_timeout_start(0xFFFFFFFEU, 2U);
    MDRV_TEST_ASSERT_EQ_U32(0U, zero_deadline);
    MDRV_TEST_ASSERT_FALSE(mdrv_timeout_expired(0xFFFFFFFFU, zero_deadline));
    MDRV_TEST_ASSERT_EQ_U32(1U, mdrv_timeout_remaining(0xFFFFFFFFU, zero_deadline));
    MDRV_TEST_ASSERT_TRUE(mdrv_timeout_expired(0U, zero_deadline));
    MDRV_TEST_ASSERT_EQ_U32(0U, mdrv_timeout_remaining(0U, zero_deadline));
}

static void test_timeout_zero_and_half_range_boundaries(void) {
    /* Nonblocking deadline expires immediately */
    mdrv_timeout_t nb_deadline = mdrv_timeout_start(0xFFFFFFFEU, MDRV_TIMEOUT_NONBLOCKING);
    MDRV_TEST_ASSERT_EQ_U32(0xFFFFFFFEU, nb_deadline);
    MDRV_TEST_ASSERT_TRUE(mdrv_timeout_expired(0xFFFFFFFEU, nb_deadline));
    MDRV_TEST_ASSERT_EQ_U32(0U, mdrv_timeout_remaining(0xFFFFFFFEU, nb_deadline));

    /* Largest signed span (< 2^31 ms) across wrap */
    const uint32_t max_span = 0x7FFFFFFFU;
    mdrv_timeout_t far_deadline = mdrv_timeout_start(0xFFFFFF00U, max_span);
    MDRV_TEST_ASSERT_EQ_U32(0x7FFFFEFFU, far_deadline);
    MDRV_TEST_ASSERT_FALSE(mdrv_timeout_expired(0xFFFFFF00U, far_deadline));
    MDRV_TEST_ASSERT_EQ_U32(max_span, mdrv_timeout_remaining(0xFFFFFF00U, far_deadline));
    MDRV_TEST_ASSERT_FALSE(mdrv_timeout_expired(0x7FFFFEFEU, far_deadline));
    MDRV_TEST_ASSERT_EQ_U32(1U, mdrv_timeout_remaining(0x7FFFFEFEU, far_deadline));
    MDRV_TEST_ASSERT_TRUE(mdrv_timeout_expired(0x7FFFFEFFU, far_deadline));
    MDRV_TEST_ASSERT_EQ_U32(0U, mdrv_timeout_remaining(0x7FFFFEFFU, far_deadline));
    MDRV_TEST_ASSERT_TRUE(mdrv_timeout_expired(0x80000000U, far_deadline));
    MDRV_TEST_ASSERT_EQ_U32(0U, mdrv_timeout_remaining(0x80000000U, far_deadline));
}

int main(void) {
    const mdrv_test_case_t cases[] = {
        {"timeout_normal_progression", test_timeout_normal_progression},
        {"timeout_wraparound_across_u32_max", test_timeout_wraparound_across_u32_max},
        {"timeout_zero_and_half_range_boundaries", test_timeout_zero_and_half_range_boundaries},
    };
    return mdrv_test_run_all(cases, sizeof(cases) / sizeof(cases[0]), "core_timeout_c11");
}
