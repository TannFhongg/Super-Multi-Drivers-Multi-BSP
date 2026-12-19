extern "C" {
#include "fake_uart_port.h"
#include "mdrv_test.h"
}

extern "C" void mdrv_uart_irq_handler(mdrv_uart_id_t id) {
    (void)id;
}

namespace {

void test_fake_uart_cpp17_interop(void) {
    mdrv_uart_port_state_t ps = {{0U}};
    mdrv_uart_config_t cfg = MDRV_UART_CONFIG_DEFAULT;
    mdrv_uart_baud_t baud = {0U, 0x0271U, 115200U};

    mdrv_fake_uart_reset();
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_port_id_valid(MDRV_UART1));
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_port_format_supported(MDRV_UART_FMT_9N1));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_port_init(&ps, MDRV_UART1, &cfg, &baud));
    mdrv_uart_port_deinit(&ps);
}

}  // namespace

int main() {
    const mdrv_test_case_t cases[] = {
        {"fake_uart_cpp17_interop", test_fake_uart_cpp17_interop},
    };
    return mdrv_test_run_all(cases, sizeof(cases) / sizeof(cases[0]), "fake_uart_port_cpp17");
}
