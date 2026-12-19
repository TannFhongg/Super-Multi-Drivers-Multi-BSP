#include "core/crit.h"
#include "core/ringbuf.h"
#include "core/timeout.h"
#include "mdrv/status.h"
#include "mdrv_test.h"

namespace {

bool cpp_str_eq(const char *a, const char *b) {
    if ((a == nullptr) || (b == nullptr)) {
        return false;
    }
    size_t i = 0U;
    while ((a[i] != '\0') && (b[i] != '\0')) {
        if (a[i] != b[i]) {
            return false;
        }
        i++;
    }
    return (a[i] == '\0') && (b[i] == '\0');
}

void test_core_cpp17_interop(void) {
    uint8_t storage[4] = {0U};
    uint8_t val = 0U;
    mdrv_ringbuf_t rb{};

    MDRV_TEST_ASSERT_TRUE(mdrv_ringbuf_init(&rb, storage, sizeof(storage)));
    MDRV_TEST_ASSERT_TRUE(mdrv_ringbuf_push(&rb, 0x7EU));
    MDRV_TEST_ASSERT_TRUE(mdrv_ringbuf_pop(&rb, &val));
    MDRV_TEST_ASSERT_EQ_U32(0x7EU, static_cast<uint32_t>(val));

    mdrv_test_tick_reset(0xFFFFFFFCU);
    mdrv_test_tick_set_auto_step_ms(2U);
    uint32_t now = mdrv_tick_now_ms();
    mdrv_timeout_t deadline = mdrv_timeout_start(now, 4U);
    MDRV_TEST_ASSERT_FALSE(mdrv_timeout_expired(now, deadline));
    uint32_t later = mdrv_tick_now_ms();
    MDRV_TEST_ASSERT_FALSE(mdrv_timeout_expired(later, deadline));
    uint32_t hit = mdrv_tick_now_ms();
    MDRV_TEST_ASSERT_TRUE(mdrv_timeout_expired(hit, deadline));

    mdrv_crit_key_t k = mdrv_crit_lock();
    MDRV_TEST_ASSERT_TRUE(mdrv_test_crit_is_active());
    mdrv_crit_unlock(k);
    MDRV_TEST_ASSERT_FALSE(mdrv_test_crit_is_active());

    MDRV_TEST_ASSERT_TRUE(cpp_str_eq(mdrv_status_str(MDRV_OK), "MDRV_OK"));
    MDRV_TEST_ASSERT_TRUE(cpp_str_eq(mdrv_status_str(MDRV_ERR_ABORTED), "MDRV_ERR_ABORTED"));
    MDRV_TEST_ASSERT_TRUE(cpp_str_eq(mdrv_status_str(MDRV_ERR_COUNT), "MDRV_ERR_UNKNOWN"));
    MDRV_TEST_ASSERT_TRUE(
        cpp_str_eq(mdrv_status_str(static_cast<mdrv_status_t>(15)), "MDRV_ERR_UNKNOWN"));
}

}  // namespace

int main() {
    const mdrv_test_case_t cases[] = {
        {"core_cpp17_interop", test_core_cpp17_interop},
    };
    return mdrv_test_run_all(cases, sizeof(cases) / sizeof(cases[0]), "core_cpp17");
}
