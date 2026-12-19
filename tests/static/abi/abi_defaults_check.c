#include "mdrv/board.h"
#include "mdrv/can.h"
#include "mdrv/caps.h"
#include "mdrv/dma.h"
#include "mdrv/i2c.h"
#include "mdrv/spi.h"
#include "mdrv/types.h"
#include "mdrv/uart.h"
#include "mdrv_test.h"

/* Compile-time ABI guards on caller-owned handle layouts (ADR-0001). */
_Static_assert(sizeof(mdrv_dma_t) == (24U * sizeof(mdrv_priv_word_t)),
               "mdrv_dma_t handle layout changed");
_Static_assert(sizeof(mdrv_uart_t) == (48U * sizeof(mdrv_priv_word_t)),
               "mdrv_uart_t handle layout changed");
_Static_assert(sizeof(mdrv_spi_bus_t) == (40U * sizeof(mdrv_priv_word_t)),
               "mdrv_spi_bus_t handle layout changed");
_Static_assert(sizeof(mdrv_i2c_bus_t) == (48U * sizeof(mdrv_priv_word_t)),
               "mdrv_i2c_bus_t handle layout changed");
_Static_assert(sizeof(mdrv_can_t) == (56U * sizeof(mdrv_priv_word_t)),
               "mdrv_can_t handle layout changed");

_Static_assert(_Alignof(mdrv_dma_t) >= _Alignof(mdrv_priv_word_t), "dma align");
_Static_assert(_Alignof(mdrv_uart_t) >= _Alignof(mdrv_priv_word_t), "uart align");
_Static_assert(_Alignof(mdrv_spi_bus_t) >= _Alignof(mdrv_priv_word_t), "spi align");
_Static_assert(_Alignof(mdrv_i2c_bus_t) >= _Alignof(mdrv_priv_word_t), "i2c align");
_Static_assert(_Alignof(mdrv_can_t) >= _Alignof(mdrv_priv_word_t), "can align");

static void test_all_default_macros_instantiate_c11(void) {
    const mdrv_dma_config_t dma_cfg = MDRV_DMA_CONFIG_DEFAULT;
    const mdrv_uart_config_t uart_cfg = MDRV_UART_CONFIG_DEFAULT;
    const mdrv_spi_bus_config_t spi_bus = MDRV_SPI_BUS_CONFIG_DEFAULT;
    const mdrv_spi_device_t spi_dev = MDRV_SPI_DEVICE_DEFAULT;
    const mdrv_i2c_bus_config_t i2c_bus = MDRV_I2C_BUS_CONFIG_DEFAULT;
    const mdrv_i2c_device_t i2c_dev = MDRV_I2C_DEVICE_DEFAULT;
    const mdrv_can_config_t can_cfg = MDRV_CAN_CONFIG_DEFAULT;

    MDRV_TEST_ASSERT_EQ_U32(1U, (uint32_t)dma_cfg.channel);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_DMA_WIDTH_8, (int32_t)dma_cfg.width);
    MDRV_TEST_ASSERT_NULL(dma_cfg.cb);

    MDRV_TEST_ASSERT_EQ_U32(115200U, uart_cfg.baud);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_UART_FMT_8N1, (int32_t)uart_cfg.format);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_XFER_POLL, (int32_t)uart_cfg.tx_mode);
    MDRV_TEST_ASSERT_NULL(uart_cfg.tx_dma);

    MDRV_TEST_ASSERT_EQ_U32(8U, (uint32_t)spi_bus.frame_bits);
    MDRV_TEST_ASSERT_EQ_U32(1000000U, spi_bus.max_sck_hz);
    MDRV_TEST_ASSERT_NULL(spi_dev.cs);

    MDRV_TEST_ASSERT_EQ_U32(100000U, i2c_bus.scl_hz);
    MDRV_TEST_ASSERT_EQ_U32(0U, (uint32_t)i2c_dev.addr_7bit);
    MDRV_TEST_ASSERT_EQ_U32(0U, i2c_dev.timeout_ms);

    MDRV_TEST_ASSERT_EQ_U32(500000U, can_cfg.bitrate);
    MDRV_TEST_ASSERT_EQ_U32(875U, can_cfg.sample_point_permille);
    MDRV_TEST_ASSERT_TRUE(can_cfg.auto_bus_off);
    MDRV_TEST_ASSERT_NULL(can_cfg.filters);

#if defined(MDRV_FAMILY_F4) && MDRV_FAMILY_F4
    MDRV_TEST_ASSERT_EQ_U32(0U, (uint32_t)MDRV_HAS_CAN);
    MDRV_TEST_ASSERT_EQ_U32(0U, (uint32_t)MDRV_CAN_MAX_FILTERS);
#elif defined(MDRV_FAMILY_F1) && MDRV_FAMILY_F1
    MDRV_TEST_ASSERT_EQ_U32(1U, (uint32_t)MDRV_HAS_CAN);
    MDRV_TEST_ASSERT_EQ_U32(14U, (uint32_t)MDRV_CAN_MAX_FILTERS);
#elif defined(MDRV_FAMILY_H7) && MDRV_FAMILY_H7
    MDRV_TEST_ASSERT_EQ_U32(1U, (uint32_t)MDRV_HAS_CAN);
    MDRV_TEST_ASSERT_EQ_U32(24U, (uint32_t)MDRV_CAN_MAX_FILTERS);
#endif
}

int main(void) {
    const mdrv_test_case_t cases[] = {
        {"all_default_macros_instantiate_c11", test_all_default_macros_instantiate_c11},
    };
    return mdrv_test_run_all(cases, sizeof(cases) / sizeof(cases[0]), "static_abi_defaults_c11");
}
