#include <cstddef>
#include <cstdint>

#include "mdrv/board.h"
#include "mdrv/can.h"
#include "mdrv/caps.h"
#include "mdrv/dma.h"
#include "mdrv/i2c.h"
#include "mdrv/spi.h"
#include "mdrv/types.h"
#include "mdrv/uart.h"
#include "mdrv_test.h"

static_assert(sizeof(mdrv_dma_t) == (24U * sizeof(mdrv_priv_word_t)),
              "mdrv_dma_t handle layout changed");
static_assert(sizeof(mdrv_uart_t) == (48U * sizeof(mdrv_priv_word_t)),
              "mdrv_uart_t handle layout changed");
static_assert(sizeof(mdrv_spi_bus_t) == (40U * sizeof(mdrv_priv_word_t)),
              "mdrv_spi_bus_t handle layout changed");
static_assert(sizeof(mdrv_i2c_bus_t) == (48U * sizeof(mdrv_priv_word_t)),
              "mdrv_i2c_bus_t handle layout changed");
static_assert(sizeof(mdrv_can_t) == (56U * sizeof(mdrv_priv_word_t)),
              "mdrv_can_t handle layout changed");

namespace {

void test_all_default_macros_instantiate_cpp17(void) {
    const mdrv_dma_config_t dma_cfg = MDRV_DMA_CONFIG_DEFAULT;
    const mdrv_uart_config_t uart_cfg = MDRV_UART_CONFIG_DEFAULT;
    const mdrv_spi_bus_config_t spi_bus = MDRV_SPI_BUS_CONFIG_DEFAULT;
    const mdrv_spi_device_t spi_dev = MDRV_SPI_DEVICE_DEFAULT;
    const mdrv_i2c_bus_config_t i2c_bus = MDRV_I2C_BUS_CONFIG_DEFAULT;
    const mdrv_i2c_device_t i2c_dev = MDRV_I2C_DEVICE_DEFAULT;
    const mdrv_can_config_t can_cfg = MDRV_CAN_CONFIG_DEFAULT;

    MDRV_TEST_ASSERT_EQ_U32(1U, static_cast<uint32_t>(dma_cfg.channel));
    MDRV_TEST_ASSERT_EQ_U32(115200U, uart_cfg.baud);
    MDRV_TEST_ASSERT_EQ_U32(1000000U, spi_bus.max_sck_hz);
    MDRV_TEST_ASSERT_NULL(spi_dev.cs);
    MDRV_TEST_ASSERT_EQ_U32(100000U, i2c_bus.scl_hz);
    MDRV_TEST_ASSERT_EQ_U32(0U, i2c_dev.timeout_ms);
    MDRV_TEST_ASSERT_EQ_U32(500000U, can_cfg.bitrate);
    MDRV_TEST_ASSERT_NULL(can_cfg.filters);
}

}  // namespace

int main() {
    const mdrv_test_case_t cases[] = {
        {"all_default_macros_instantiate_cpp17", test_all_default_macros_instantiate_cpp17},
    };
    return mdrv_test_run_all(cases, sizeof(cases) / sizeof(cases[0]), "static_abi_defaults_cpp17");
}
