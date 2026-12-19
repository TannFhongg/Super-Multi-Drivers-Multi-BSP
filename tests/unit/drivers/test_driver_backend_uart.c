/* test_driver_backend_uart.c — permanent register-level regression tests for
 * the REAL src/port/<family>/uart_v1.c | uart_v2.c backends against A3's
 * shadow CMSIS register bank (mdrv_add_backend_test).
 *
 * Complements test_port_backend.c (QA self-test) without repeating its cases:
 *  - TX data mask per frame format: 7-bit data formats (7N1/7E1/7O1) must
 *    mask the written data word to 7 data bits and 8-bit formats to 8 data
 *    bits instead of passing 9 bits (0x1FF) to DR/TDR (uart_port.h);
 *  - every valid instance on the family (incl. F4 USART6, F1 USART3, H7
 *    UART4..UART8) initialises its own USART block and NVIC IRQn, toggles
 *    IRQ enable/disable on that exact line and deinit masks/clears it;
 *  - DMA data-register address per instance and direction.
 */
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "backend_test_support.h"
#include "mdrv/board.h"
#include "mdrv/uart.h"
#include "mdrv_host_hooks.h"
#include "mdrv_reg_shim.h"
#include "mdrv_test.h"
#include "reg.h"
#include "uart/uart_port.h"

#if defined(MDRV_FAMILY_F1) && MDRV_FAMILY_F1
#include "mdrv_shadow_f1.h"
#define TB_UART_FAMILY 1
#elif defined(MDRV_FAMILY_F4) && MDRV_FAMILY_F4
#include "mdrv_shadow_f4.h"
#define TB_UART_FAMILY 4
#else
#include "mdrv_shadow_h7.h"
#define TB_UART_FAMILY 7
#define TB_UART_H7 1
#endif

#define TB_UART MDRV_UART1
#define TB_USART USART1

/* board_tick_ms()/board_periph_clock_hz() and the IRQ dispatcher stubs are
 * provided by backend_test_support.c (shared with test_port_backend_*). */
static void tb_reset(void) {
    mdrv_reg_shim_reset();
    mdrv_host_hooks_reset();
    backend_test_reset_irq_log();
    mdrv_test_tick_reset(0U);
#if defined(TB_UART_FAMILY) && TB_UART_FAMILY == 1
    mdrv_shadow_f1_reset();
    mdrv_shadow_f1_attach();
#elif defined(TB_UART_FAMILY) && TB_UART_FAMILY == 4
    mdrv_shadow_f4_reset();
    mdrv_shadow_f4_attach();
#else
    mdrv_shadow_h7_reset();
    mdrv_shadow_h7_attach();
#endif
}

#if defined(TB_UART_FAMILY) && TB_UART_FAMILY == 1
static bool tb_id_valid(uint32_t id) {
    return (id >= 1U) && (id <= 3U);
}
static USART_TypeDef *tb_usart(uint32_t id) {
    if (id == 1U) {
        return USART1;
    }
    if (id == 2U) {
        return USART2;
    }
    return (id == 3U) ? USART3 : NULL;
}
static uint32_t tb_uart_irqn(uint32_t id) {
    if (id == 1U) {
        return (uint32_t)USART1_IRQn;
    }
    return (id == 2U) ? (uint32_t)USART2_IRQn : (uint32_t)USART3_IRQn;
}
#elif defined(TB_UART_FAMILY) && TB_UART_FAMILY == 4
static bool tb_id_valid(uint32_t id) {
    return (id == 1U) || (id == 2U) || (id == 6U);
}
static USART_TypeDef *tb_usart(uint32_t id) {
    if (id == 1U) {
        return USART1;
    }
    if (id == 2U) {
        return USART2;
    }
    return (id == 6U) ? USART6 : NULL;
}
static uint32_t tb_uart_irqn(uint32_t id) {
    if (id == 1U) {
        return (uint32_t)USART1_IRQn;
    }
    if (id == 2U) {
        return (uint32_t)USART2_IRQn;
    }
    return (uint32_t)USART6_IRQn;
}
#else
static bool tb_id_valid(uint32_t id) {
    return (id >= 1U) && (id <= 8U);
}
static USART_TypeDef *tb_usart(uint32_t id) {
    switch (id) {
    case 1U:
        return USART1;
    case 2U:
        return USART2;
    case 3U:
        return USART3;
    case 4U:
        return UART4;
    case 5U:
        return UART5;
    case 6U:
        return USART6;
    case 7U:
        return UART7;
    case 8U:
        return UART8;
    default:
        return NULL;
    }
}
static uint32_t tb_uart_irqn(uint32_t id) {
    switch (id) {
    case 1U:
        return (uint32_t)USART1_IRQn;
    case 2U:
        return (uint32_t)USART2_IRQn;
    case 3U:
        return (uint32_t)USART3_IRQn;
    case 4U:
        return (uint32_t)UART4_IRQn;
    case 5U:
        return (uint32_t)UART5_IRQn;
    case 6U:
        return (uint32_t)USART6_IRQn;
    case 7U:
        return (uint32_t)UART7_IRQn;
    default:
        return (uint32_t)UART8_IRQn;
    }
}
#endif

static bool tb_uart_clock_enabled(uint32_t id) {
#if defined(TB_UART_FAMILY) && TB_UART_FAMILY == 1
    return mdrv_shadow_f1_uart_clock_enabled(id - 1U);
#elif defined(TB_UART_FAMILY) && TB_UART_FAMILY == 4
    uint32_t idx = (id == 1U) ? 0U : ((id == 2U) ? 1U : 2U);
    return mdrv_shadow_f4_uart_clock_enabled(idx);
#else
    return mdrv_shadow_h7_uart_clock_enabled(id - 1U);
#endif
}

static uint32_t tb_tx_reg_value(USART_TypeDef *u) {
#if defined(TB_UART_H7)
    return u->TDR;
#else
    return u->DR;
#endif
}

static uint32_t tb_expected_tx_mask(mdrv_uart_format_t fmt) {
    if ((fmt == MDRV_UART_FMT_7N1) || (fmt == MDRV_UART_FMT_7E1) || (fmt == MDRV_UART_FMT_7O1)) {
        return 0x7FU;
    }
    return 0xFFU;
}

static mdrv_uart_baud_t tb_baud_115200(void) {
    mdrv_uart_baud_t b = {0U, 625U, 115200U};
    return b;
}

static void test_uart_tx_data_mask_formats(void) {
    static const mdrv_uart_format_t k_fmts[] = {
        MDRV_UART_FMT_8N1, MDRV_UART_FMT_8E1, MDRV_UART_FMT_8O1, MDRV_UART_FMT_8N2,
        MDRV_UART_FMT_7N1, MDRV_UART_FMT_7E1, MDRV_UART_FMT_7O1,
    };
    static const uint32_t k_data[] = {0x1FFU, 0x1A5U, 0x0FFU};

    for (size_t fi = 0U; fi < (sizeof(k_fmts) / sizeof(k_fmts[0])); fi++) {
        mdrv_uart_format_t fmt = k_fmts[fi];
        uint32_t mask;

        if (!mdrv_uart_port_format_supported(fmt)) {
            continue; /* 7N1 is unsupported on v1 (F1/F4) */
        }
        mask = tb_expected_tx_mask(fmt);
        for (size_t di = 0U; di < (sizeof(k_data) / sizeof(k_data[0])); di++) {
            mdrv_uart_config_t cfg = MDRV_UART_CONFIG_DEFAULT;
            mdrv_uart_baud_t baud = tb_baud_115200();
            mdrv_uart_port_state_t ps;

            tb_reset();
            (void)memset(&ps, 0, sizeof(ps));
            cfg.format = fmt;
            MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_port_init(&ps, TB_UART, &cfg, &baud));
            mdrv_uart_port_tx_put(&ps, k_data[di]);
            MDRV_TEST_ASSERT_EQ_U32(k_data[di] & mask, tb_tx_reg_value(TB_USART));
            MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_reg_shim_oob_count());
            mdrv_uart_port_deinit(&ps);
        }
    }
}

static void test_uart_instances_nvic_and_dma_addr(void) {
    for (uint32_t id = 1U; id <= 8U; id++) {
        mdrv_uart_config_t cfg = MDRV_UART_CONFIG_DEFAULT;
        mdrv_uart_baud_t baud = tb_baud_115200();
        mdrv_uart_port_state_t ps;
        mdrv_host_hook_entry_t call;
        USART_TypeDef *u;
        uint32_t irqn;

        if (!tb_id_valid(id)) {
            continue;
        }
        u = tb_usart(id);
        irqn = tb_uart_irqn(id);
        MDRV_TEST_ASSERT_NOT_NULL(u);
        tb_reset();
        (void)memset(&ps, 0, sizeof(ps));
        cfg.format = MDRV_UART_FMT_8N1;
        MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                                mdrv_uart_port_init(&ps, (mdrv_uart_id_t)id, &cfg, &baud));
        MDRV_TEST_ASSERT_TRUE(tb_uart_clock_enabled(id));
        /* This instance's block is programmed; the others stay untouched. */
        MDRV_TEST_ASSERT_EQ_U32(USART_CR1_UE | USART_CR1_TE | USART_CR1_RE,
                                reg_read32(&u->CR1) & (USART_CR1_UE | USART_CR1_TE | USART_CR1_RE));
        for (uint32_t other = 1U; other <= 8U; other++) {
            if (tb_id_valid(other) && (other != id)) {
                USART_TypeDef *o = tb_usart(other);
                MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&o->CR1));
                MDRV_TEST_ASSERT_FALSE(tb_uart_clock_enabled(other));
            }
        }
        /* DR address per direction (F1/F4: shared DR; H7: TDR / RDR). */
#if defined(TB_UART_H7)
        MDRV_TEST_ASSERT_EQ_U32((uint32_t)(uintptr_t)&u->TDR,
                                mdrv_uart_port_dma_addr(&ps, MDRV_DIR_TX));
        MDRV_TEST_ASSERT_EQ_U32((uint32_t)(uintptr_t)&u->RDR,
                                mdrv_uart_port_dma_addr(&ps, MDRV_DIR_RX));
#else
        MDRV_TEST_ASSERT_EQ_U32((uint32_t)(uintptr_t)&u->DR,
                                mdrv_uart_port_dma_addr(&ps, MDRV_DIR_TX));
        MDRV_TEST_ASSERT_EQ_U32((uint32_t)(uintptr_t)&u->DR,
                                mdrv_uart_port_dma_addr(&ps, MDRV_DIR_RX));
#endif

        /* irq_enable/disable target this instance's NVIC line. */
        mdrv_host_hooks_reset();
        mdrv_uart_port_irq_enable(&ps, true);
        MDRV_TEST_ASSERT_TRUE(mdrv_host_hooks_last_nvic_call(&call));
        MDRV_TEST_ASSERT_EQ_U32(irqn, call.irqn);
        MDRV_TEST_ASSERT_EQ_U32(MDRV_HOST_HOOK_NVIC_ENABLE_IRQ, call.op);
        mdrv_uart_port_irq_enable(&ps, false);
        MDRV_TEST_ASSERT_TRUE(mdrv_host_hooks_last_nvic_call(&call));
        MDRV_TEST_ASSERT_EQ_U32(MDRV_HOST_HOOK_NVIC_CLEAR_PENDING, call.op);
        MDRV_TEST_ASSERT_EQ_U32(irqn, call.irqn);
        MDRV_TEST_ASSERT_TRUE(mdrv_host_hooks_op_count(MDRV_HOST_HOOK_NVIC_DISABLE_IRQ) >= 1U);

        mdrv_host_hooks_reset();
        mdrv_uart_port_deinit(&ps);
        MDRV_TEST_ASSERT_FALSE(tb_uart_clock_enabled(id));
        MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&u->CR1));
        MDRV_TEST_ASSERT_TRUE(mdrv_host_hooks_last_nvic_call(&call));
        MDRV_TEST_ASSERT_EQ_U32(irqn, call.irqn);
        MDRV_TEST_ASSERT_TRUE(mdrv_host_hooks_op_count(MDRV_HOST_HOOK_NVIC_DISABLE_IRQ) >= 1U);
        MDRV_TEST_ASSERT_TRUE(mdrv_host_hooks_op_count(MDRV_HOST_HOOK_NVIC_CLEAR_PENDING) >= 1U);
        MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_reg_shim_oob_count());
    }
}

/* Init must enable the NVIC line per uart_port.h (kept separate so the
 * per-instance mapping test above can report its own failure first). */
static void test_uart_init_enables_nvic_per_instance(void) {
    for (uint32_t id = 1U; id <= 8U; id++) {
        mdrv_uart_config_t cfg = MDRV_UART_CONFIG_DEFAULT;
        mdrv_uart_baud_t baud = tb_baud_115200();
        mdrv_uart_port_state_t ps;
        mdrv_host_hook_entry_t call;
        uint32_t irqn;

        if (!tb_id_valid(id)) {
            continue;
        }
        irqn = tb_uart_irqn(id);
        tb_reset();
        (void)memset(&ps, 0, sizeof(ps));
        cfg.format = MDRV_UART_FMT_8N1;
        MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                                mdrv_uart_port_init(&ps, (mdrv_uart_id_t)id, &cfg, &baud));
        MDRV_TEST_ASSERT_TRUE(mdrv_host_hooks_op_count(MDRV_HOST_HOOK_NVIC_ENABLE_IRQ) >= 1U);
        MDRV_TEST_ASSERT_TRUE(mdrv_host_hooks_last_nvic_call(&call));
        MDRV_TEST_ASSERT_EQ_U32(irqn, call.irqn);
        MDRV_TEST_ASSERT_EQ_U32(MDRV_HOST_HOOK_NVIC_ENABLE_IRQ, call.op);
        mdrv_uart_port_deinit(&ps);
        MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_reg_shim_oob_count());
    }
}

int main(void) {
    const mdrv_test_case_t cases[] = {
        {"uart_tx_data_mask_formats", test_uart_tx_data_mask_formats},
        {"uart_instances_nvic_and_dma_addr", test_uart_instances_nvic_and_dma_addr},
        {"uart_init_enables_nvic_per_instance", test_uart_init_enables_nvic_per_instance},
    };
    return mdrv_test_run_all(cases, sizeof(cases) / sizeof(cases[0]), "driver_backend_uart");
}
