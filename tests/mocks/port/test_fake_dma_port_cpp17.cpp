extern "C" {
#include "fake_dma_port.h"
#include "mdrv_test.h"
}

extern "C" void mdrv_dma_irq_handler(mdrv_dma_ctrl_t ctrl, uint8_t channel) {
    (void)ctrl;
    (void)channel;
}

namespace {

void test_fake_dma_cpp17_interop(void) {
    mdrv_dma_port_state_t ps = {{0U}};
    mdrv_dma_config_t cfg = MDRV_DMA_CONFIG_DEFAULT;
    mdrv_dma_route_t route = {MDRV_DMA1, 0U, 0U};

    mdrv_fake_dma_reset();
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_validate(&cfg));
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_port_map_uart(MDRV_UART1, MDRV_DIR_RX, &route));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_init(&ps, &cfg));
    mdrv_dma_port_deinit(&ps);
}

}  // namespace

int main() {
    const mdrv_test_case_t cases[] = {
        {"fake_dma_cpp17_interop", test_fake_dma_cpp17_interop},
    };
    return mdrv_test_run_all(cases, sizeof(cases) / sizeof(cases[0]), "fake_dma_port_cpp17");
}
