#include "fake_port_common.h"
#include "mdrv_reg_shim.h"
#include "mdrv_test.h"

namespace {

void test_cpp17_interop(void) {
    volatile uint32_t reg_word = 0U;
    mdrv_reg_shim_reset();
    mdrv_reg_shim_write32(&reg_word, 0xCAFE0001U);
    MDRV_TEST_ASSERT_EQ_U32(0xCAFE0001U, mdrv_reg_shim_read32(&reg_word));

    mdrv_fake_status_queue_t q{};
    mdrv_fake_queue_reset(&q, 0);
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_queue_push(&q, 7));
    MDRV_TEST_ASSERT_EQ_I32(7, mdrv_fake_queue_pop(&q));
}

}  // namespace

int main() {
    const mdrv_test_case_t cases[] = {
        {"cpp17_interop", test_cpp17_interop},
    };
    return mdrv_test_run_all(cases, sizeof(cases) / sizeof(cases[0]), "support_selftest_cpp17");
}
