#include "mdrv_test.h"
#include "mdrv_uart_model.h"
#include "vectors/uart_baud_vectors.h"

namespace {

void test_cpp17_uart_model_interop(void) {
    uint8_t rx_buf[4]{};
    uint8_t rx_err[4]{};
    uint8_t payload[2]{0x42U, 0x59U};
    uint8_t out_b = 0U;
    uint8_t out_e = 0U;
    mdrv_uart_model_t m{};
    mdrv_uart_baud_result_t brr{};

    MDRV_TEST_ASSERT_TRUE(
        mdrv_uart_model_compute_brr(MDRV_MODEL_FAM_F4, 100000000U, 921600U, true, &brr));
    MDRV_TEST_ASSERT_EQ_U32(0x00D5U, static_cast<uint32_t>(brr.brr));
    MDRV_TEST_ASSERT_TRUE(k_mdrv_uart_baud_vector_count >= 30U);

    MDRV_TEST_ASSERT_TRUE(mdrv_uart_model_init(&m, rx_buf, rx_err, sizeof(rx_buf), false));
    mdrv_uart_model_set_loopback(&m, true);
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_model_tx_start(&m, payload, sizeof(payload)));
    MDRV_TEST_ASSERT_EQ_SIZE(2U, mdrv_uart_model_tx_step(&m, 4U, MDRV_MODEL_UART_ERR_NONE));
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_model_rx_pop(&m, &out_b, &out_e));
    MDRV_TEST_ASSERT_EQ_U32(0x42U, static_cast<uint32_t>(out_b));
}

}  // namespace

int main() {
    const mdrv_test_case_t cases[] = {
        {"cpp17_uart_model_interop", test_cpp17_uart_model_interop},
    };
    return mdrv_test_run_all(cases, sizeof(cases) / sizeof(cases[0]), "uart_model_cpp17");
}
