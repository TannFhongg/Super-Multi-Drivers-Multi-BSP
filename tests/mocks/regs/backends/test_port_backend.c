/* test_port_backend.c — QA register-level self-tests that compile the REAL
 * src/port/<family> C sources backends against the shadow CMSIS register bank
 * (not the link-time fake ports) and exercise representative register
 * sequences: RCC gating, DMA init/start/stop/EN-clear/IRQ flags, UART frame
 * bits/status clear/IRQ/DMA control, IRQ vector glue forwarding, and host
 * address safety (all register accesses stay inside the shadow bank).
 *
 * Built once per family via mdrv_add_backend_test(); skipped cleanly when the
 * A2 backend sources are not present on the branch. A2 owns the permanent
 * tests/unit/drivers suite; this is the QA harness self-test.
 */
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "backend_test_support.h"
#include "dma/dma_port.h"
#include "mdrv/board.h"
#include "mdrv/dma.h"
#include "mdrv/uart.h"
#include "mdrv_host_hooks.h"
#include "mdrv_reg_shim.h"
#include "mdrv_test.h"
#include "reg.h"
#include "uart/uart_port.h"

#if defined(MDRV_FAMILY_F1) && MDRV_FAMILY_F1
#include "mdrv_shadow_f1.h"
#define T_FAMILY_F1 1
#define T_DMA_CTRL MDRV_DMA1
#define T_DMA_CTRL_IDX 0U
#define T_DMA_SLOT 4U /* channel 4: USART1 TX */
#define T_DMA_SLOT_IDX 3U
#define T_DMA_REQUEST 0U
#define T_DMA_FLAG_SHIFT 12U /* (channel 4 - 1) * 4 */
#define T_DMA_FLAG_TC 1U
#define T_DMA_FLAG_HT 2U
#define T_DMA_FLAG_TE 3U
#define T_DMA_IRQN ((uint32_t)DMA1_Channel4_IRQn)
#define T_DMA_CCR_REG (&DMA1_Channel4->CCR)
#define T_DMA_COUNT_REG (&DMA1_Channel4->CNDTR)
#define T_DMA_PAR_REG (&DMA1_Channel4->CPAR)
#define T_DMA_MAR_REG (&DMA1_Channel4->CMAR)
#define T_DMA_STATUS_REG (&DMA1->ISR)
#define T_EN_MASK DMA_CCR_EN_Msk
#define T_MINC_MASK DMA_CCR_MINC_Msk
#define T_PINC_MASK DMA_CCR_PINC_Msk
#define T_CIRC_MASK DMA_CCR_CIRC_Msk
#define T_TCIE_MASK DMA_CCR_TCIE_Msk
#define T_TEIE_MASK DMA_CCR_TEIE_Msk
#define T_DMEIE_MASK 0UL
#define T_DIR_MASK DMA_CCR_DIR_Msk
#define T_DIR_TX DMA_CCR_DIR
#define T_DIR_RX 0UL
#define T_PSIZE_POS DMA_CCR_PSIZE_Pos
#define T_MSIZE_POS DMA_CCR_MSIZE_Pos
#define T_PSIZE_MASK DMA_CCR_PSIZE_Msk
#define T_MSIZE_MASK DMA_CCR_MSIZE_Msk
#define T_PL_POS DMA_CCR_PL_Pos
#define T_PL_MASK DMA_CCR_PL_Msk
#define T_MEM2MEM_MASK DMA_CCR_MEM2MEM_Msk
#elif defined(MDRV_FAMILY_F4) && MDRV_FAMILY_F4
#include "mdrv_shadow_f4.h"
#define T_FAMILY_F4 1
#define T_DMA_CTRL MDRV_DMA2
#define T_DMA_CTRL_IDX 1U
#define T_DMA_SLOT 7U /* stream 7: USART1 TX (CHSEL 4) */
#define T_DMA_SLOT_IDX 7U
#define T_DMA_REQUEST 4U
#define T_DMA_FLAG_SHIFT 22U /* high stream 7 */
#define T_DMA_FLAG_TC 5U
#define T_DMA_FLAG_HT 4U
#define T_DMA_FLAG_TE 3U
#define T_DMA_IRQN ((uint32_t)DMA2_Stream7_IRQn)
#define T_DMA_CCR_REG (&DMA2_Stream7->CR)
#define T_DMA_COUNT_REG (&DMA2_Stream7->NDTR)
#define T_DMA_PAR_REG (&DMA2_Stream7->PAR)
#define T_DMA_MAR_REG (&DMA2_Stream7->M0AR)
#define T_DMA_FCR_REG (&DMA2_Stream7->FCR)
#define T_DMA_STATUS_REG (&DMA2->HISR)
#define T_EN_MASK DMA_SxCR_EN_Msk
#define T_MINC_MASK DMA_SxCR_MINC_Msk
#define T_PINC_MASK DMA_SxCR_PINC_Msk
#define T_CIRC_MASK DMA_SxCR_CIRC_Msk
#define T_TCIE_MASK DMA_SxCR_TCIE_Msk
#define T_TEIE_MASK DMA_SxCR_TEIE_Msk
#define T_DMEIE_MASK DMA_SxCR_DMEIE_Msk
#define T_DIR_MASK DMA_SxCR_DIR_Msk
#define T_DIR_TX DMA_SxCR_DIR_0
#define T_DIR_RX 0UL
#define T_PSIZE_POS DMA_SxCR_PSIZE_Pos
#define T_MSIZE_POS DMA_SxCR_MSIZE_Pos
#define T_PSIZE_MASK DMA_SxCR_PSIZE_Msk
#define T_MSIZE_MASK DMA_SxCR_MSIZE_Msk
#define T_PL_POS DMA_SxCR_PL_Pos
#define T_PL_MASK DMA_SxCR_PL_Msk
#define T_MEM2MEM_MASK 0UL
#else
#include "mdrv_shadow_h7.h"
#define T_FAMILY_H7 1
#define T_DMA_CTRL MDRV_DMA1
#define T_DMA_CTRL_IDX 0U
#define T_DMA_SLOT 0U /* stream 0: USART1 TX (DMAMUX request 42) */
#define T_DMA_SLOT_IDX 0U
#define T_DMA_REQUEST 42U
#define T_DMA_FLAG_SHIFT 0U /* low stream 0 */
#define T_DMA_FLAG_TC 5U
#define T_DMA_FLAG_HT 4U
#define T_DMA_FLAG_TE 3U
#define T_DMA_IRQN ((uint32_t)DMA1_Stream0_IRQn)
#define T_DMA_CCR_REG (&DMA1_Stream0->CR)
#define T_DMA_COUNT_REG (&DMA1_Stream0->NDTR)
#define T_DMA_PAR_REG (&DMA1_Stream0->PAR)
#define T_DMA_MAR_REG (&DMA1_Stream0->M0AR)
#define T_DMA_FCR_REG (&DMA1_Stream0->FCR)
#define T_DMA_STATUS_REG (&DMA1->LISR)
#define T_EN_MASK DMA_SxCR_EN_Msk
#define T_MINC_MASK DMA_SxCR_MINC_Msk
#define T_PINC_MASK DMA_SxCR_PINC_Msk
#define T_CIRC_MASK DMA_SxCR_CIRC_Msk
#define T_TCIE_MASK DMA_SxCR_TCIE_Msk
#define T_TEIE_MASK DMA_SxCR_TEIE_Msk
#define T_DMEIE_MASK DMA_SxCR_DMEIE_Msk
#define T_DIR_MASK DMA_SxCR_DIR_Msk
#define T_DIR_TX DMA_SxCR_DIR_0
#define T_DIR_RX 0UL
#define T_PSIZE_POS DMA_SxCR_PSIZE_Pos
#define T_MSIZE_POS DMA_SxCR_MSIZE_Pos
#define T_PSIZE_MASK DMA_SxCR_PSIZE_Msk
#define T_MSIZE_MASK DMA_SxCR_MSIZE_Msk
#define T_PL_POS DMA_SxCR_PL_Pos
#define T_PL_MASK DMA_SxCR_PL_Msk
#define T_MEM2MEM_MASK 0UL
#endif

#define T_UART MDRV_UART1
#define T_UART_IDX 0U
#define T_UART_IRQN ((uint32_t)USART1_IRQn)
#define T_USART USART1

/* Strong vector handlers defined by src/port/<family>/irq_{dma,uart}.c. */
#if defined(T_FAMILY_F1)
void USART1_IRQHandler(void);
void USART2_IRQHandler(void);
void USART3_IRQHandler(void);
void DMA1_Channel1_IRQHandler(void);
void DMA1_Channel4_IRQHandler(void);
void DMA1_Channel7_IRQHandler(void);
#elif defined(T_FAMILY_F4)
void USART1_IRQHandler(void);
void USART2_IRQHandler(void);
void USART6_IRQHandler(void);
void DMA1_Stream0_IRQHandler(void);
void DMA1_Stream7_IRQHandler(void);
void DMA2_Stream0_IRQHandler(void);
void DMA2_Stream7_IRQHandler(void);
#else
void USART1_IRQHandler(void);
void USART2_IRQHandler(void);
void USART3_IRQHandler(void);
void UART4_IRQHandler(void);
void UART5_IRQHandler(void);
void USART6_IRQHandler(void);
void UART7_IRQHandler(void);
void UART8_IRQHandler(void);
void DMA1_Stream0_IRQHandler(void);
void DMA1_Stream7_IRQHandler(void);
void DMA2_Stream0_IRQHandler(void);
void DMA2_Stream7_IRQHandler(void);
#endif

/* ------------------------------------------------------------------ shadow */
static void shadow_reset_attach(void) {
    mdrv_reg_shim_reset();
    mdrv_host_hooks_reset();
#if defined(T_FAMILY_F1)
    mdrv_shadow_f1_reset();
    mdrv_shadow_f1_attach();
#elif defined(T_FAMILY_F4)
    mdrv_shadow_f4_reset();
    mdrv_shadow_f4_attach();
#else
    mdrv_shadow_h7_reset();
    mdrv_shadow_h7_attach();
#endif
}

static bool shadow_dma_clock_enabled(uint32_t ctrl_idx) {
#if defined(T_FAMILY_F1)
    (void)ctrl_idx;
    return mdrv_shadow_f1_dma1_clock_enabled();
#elif defined(T_FAMILY_F4)
    return mdrv_shadow_f4_dma_clock_enabled(ctrl_idx);
#else
    return mdrv_shadow_h7_dma_clock_enabled(ctrl_idx);
#endif
}

static bool shadow_uart_clock_enabled(uint32_t uart_idx) {
#if defined(T_FAMILY_F1)
    return mdrv_shadow_f1_uart_clock_enabled(uart_idx);
#elif defined(T_FAMILY_F4)
    return mdrv_shadow_f4_uart_clock_enabled(uart_idx);
#else
    return mdrv_shadow_h7_uart_clock_enabled(uart_idx);
#endif
}

static bool shadow_dma_bind_uart(uint32_t ctrl_idx, uint32_t slot_idx, uint32_t uart_idx) {
#if defined(T_FAMILY_F1)
    (void)ctrl_idx;
    return mdrv_shadow_f1_dma_bind_uart(slot_idx, uart_idx);
#elif defined(T_FAMILY_F4)
    return mdrv_shadow_f4_dma_bind_uart(ctrl_idx, slot_idx, uart_idx);
#else
    return mdrv_shadow_h7_dma_bind_uart(ctrl_idx, slot_idx, uart_idx);
#endif
}

static bool shadow_dma_bind_mem(uint32_t ctrl_idx, uint32_t slot_idx, uint8_t *buf, size_t len) {
#if defined(T_FAMILY_F1)
    (void)ctrl_idx;
    return mdrv_shadow_f1_dma_bind_mem(slot_idx, buf, len);
#elif defined(T_FAMILY_F4)
    return mdrv_shadow_f4_dma_bind_mem(ctrl_idx, slot_idx, buf, len);
#else
    return mdrv_shadow_h7_dma_bind_mem(ctrl_idx, slot_idx, buf, len);
#endif
}

static bool shadow_dma_step(uint32_t ctrl_idx, uint32_t slot_idx, size_t max_bytes) {
#if defined(T_FAMILY_F1)
    (void)ctrl_idx;
    return mdrv_shadow_f1_dma_step(slot_idx, max_bytes);
#elif defined(T_FAMILY_F4)
    return mdrv_shadow_f4_dma_step(ctrl_idx, slot_idx, max_bytes);
#else
    return mdrv_shadow_h7_dma_step(ctrl_idx, slot_idx, max_bytes);
#endif
}

static void shadow_dma_set_en_delay(uint32_t ctrl_idx, uint32_t slot_idx, uint32_t polls) {
#if defined(T_FAMILY_F1)
    (void)ctrl_idx;
    mdrv_shadow_f1_dma_set_en_clear_delay(slot_idx, polls);
#elif defined(T_FAMILY_F4)
    mdrv_shadow_f4_dma_set_en_clear_delay(ctrl_idx, slot_idx, polls);
#else
    mdrv_shadow_h7_dma_set_en_clear_delay(ctrl_idx, slot_idx, polls);
#endif
}

static bool shadow_dma_inject_error(uint32_t ctrl_idx, uint32_t slot_idx) {
#if defined(T_FAMILY_F1)
    (void)ctrl_idx;
    return mdrv_shadow_f1_dma_inject_error(slot_idx);
#elif defined(T_FAMILY_F4)
    return mdrv_shadow_f4_dma_inject_error(ctrl_idx, slot_idx, (1U << T_DMA_FLAG_TE));
#else
    return mdrv_shadow_h7_dma_inject_error(ctrl_idx, slot_idx, (1U << T_DMA_FLAG_TE));
#endif
}

static bool shadow_uart_inject_rx(uint32_t uart_idx, uint8_t byte, uint8_t err_flags) {
#if defined(T_FAMILY_F1)
    return mdrv_shadow_f1_uart_inject_rx(uart_idx, byte, err_flags);
#elif defined(T_FAMILY_F4)
    return mdrv_shadow_f4_uart_inject_rx(uart_idx, byte, err_flags);
#else
    return mdrv_shadow_h7_uart_inject_rx(uart_idx, byte, err_flags);
#endif
}

static bool shadow_uart_inject_ore(uint32_t uart_idx) {
#if defined(T_FAMILY_F1)
    return mdrv_shadow_f1_uart_inject_ore(uart_idx);
#elif defined(T_FAMILY_F4)
    return mdrv_shadow_f4_uart_inject_ore(uart_idx);
#else
    return mdrv_shadow_h7_uart_inject_ore(uart_idx);
#endif
}

static bool shadow_uart_inject_idle(uint32_t uart_idx) {
#if defined(T_FAMILY_F1)
    return mdrv_shadow_f1_uart_inject_idle(uart_idx);
#elif defined(T_FAMILY_F4)
    return mdrv_shadow_f4_uart_inject_idle(uart_idx);
#else
    return mdrv_shadow_h7_uart_inject_idle(uart_idx);
#endif
}

static const mdrv_shadow_uart_ctl_t *shadow_uart_ctl(uint32_t uart_idx) {
#if defined(T_FAMILY_F1)
    return mdrv_shadow_f1_uart_ctl(uart_idx);
#elif defined(T_FAMILY_F4)
    return mdrv_shadow_f4_uart_ctl(uart_idx);
#else
    return mdrv_shadow_h7_uart_ctl(uart_idx);
#endif
}

static uint32_t shadow_uart_brr_while_enabled(uint32_t uart_idx) {
    return shadow_uart_ctl(uart_idx)->brr_write_while_enabled_count;
}

#if defined(T_FAMILY_H7)
static uint32_t shadow_uart_presc_while_enabled(uint32_t uart_idx) {
    return shadow_uart_ctl(uart_idx)->presc_write_while_enabled_count;
}
#endif

static uint32_t dma_flag_mask(uint32_t rel_bit) {
    return (uint32_t)(1UL << (rel_bit + T_DMA_FLAG_SHIFT));
}

static mdrv_dma_config_t dma_cfg(bool circular, mdrv_dma_width_t width, mdrv_dma_prio_t prio) {
    mdrv_dma_config_t cfg = MDRV_DMA_CONFIG_DEFAULT;
    cfg.ctrl = T_DMA_CTRL;
    cfg.channel = T_DMA_SLOT;
    cfg.request = T_DMA_REQUEST;
    cfg.width = width;
    cfg.priority = prio;
    cfg.circular = circular;
    return cfg;
}

static void uart_cfg_default(mdrv_uart_config_t *cfg, mdrv_uart_format_t fmt) {
    *cfg = (mdrv_uart_config_t)MDRV_UART_CONFIG_DEFAULT;
    cfg->format = fmt;
    cfg->baud = 115200U;
}

static mdrv_uart_baud_t uart_baud_115200(void) {
    mdrv_uart_baud_t b = {0U, 625U, 115200U};
    return b;
}

static bool format_supported_expected(mdrv_uart_format_t fmt) {
#if defined(T_FAMILY_H7)
    return (uint32_t)fmt <= (uint32_t)MDRV_UART_FMT_7O1;
#else
    return ((uint32_t)fmt <= (uint32_t)MDRV_UART_FMT_7O1) && (fmt != MDRV_UART_FMT_7N1);
#endif
}

static uint32_t format_bits_expected(mdrv_uart_format_t fmt) {
    switch (fmt) {
#if defined(T_FAMILY_H7)
    case MDRV_UART_FMT_8E1:
        return USART_CR1_PCE | USART_CR1_M0;
    case MDRV_UART_FMT_8O1:
        return USART_CR1_PCE | USART_CR1_PS | USART_CR1_M0;
    case MDRV_UART_FMT_7N1:
        return USART_CR1_M1;
    case MDRV_UART_FMT_7E1:
        return USART_CR1_PCE;
    case MDRV_UART_FMT_7O1:
        return USART_CR1_PCE | USART_CR1_PS;
#else
    case MDRV_UART_FMT_8E1:
        return USART_CR1_PCE | USART_CR1_M;
    case MDRV_UART_FMT_8O1:
        return USART_CR1_PCE | USART_CR1_PS | USART_CR1_M;
    case MDRV_UART_FMT_7E1:
        return USART_CR1_PCE;
    case MDRV_UART_FMT_7O1:
        return USART_CR1_PCE | USART_CR1_PS;
#endif
    case MDRV_UART_FMT_8N1:
    case MDRV_UART_FMT_8N2:
#if !defined(T_FAMILY_H7)
    case MDRV_UART_FMT_7N1:
#endif
    case MDRV_UART_FMT_9N1:
    case MDRV_UART_FMT_9E1:
    case MDRV_UART_FMT_9O1:
    default:
        return 0U;
    }
}

/* ------------------------------------------------------------- DMA tests */
static void test_dma_map_and_validate(void) {
    mdrv_dma_route_t r;
    mdrv_dma_config_t cfg = dma_cfg(false, MDRV_DMA_WIDTH_8, MDRV_DMA_PRIO_MEDIUM);

    shadow_reset_attach();

    MDRV_TEST_ASSERT_FALSE(mdrv_dma_port_map_uart(T_UART, MDRV_DIR_TX, NULL));
    MDRV_TEST_ASSERT_FALSE(mdrv_dma_port_map_uart(T_UART, (mdrv_dir_t)9, &r));

#if defined(T_FAMILY_F1)
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_port_map_uart(MDRV_UART1, MDRV_DIR_TX, &r));
    MDRV_TEST_ASSERT_EQ_U32(MDRV_DMA1, r.ctrl);
    MDRV_TEST_ASSERT_EQ_U32(4U, r.channel);
    MDRV_TEST_ASSERT_EQ_U32(0U, r.request);
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_port_map_uart(MDRV_UART1, MDRV_DIR_RX, &r));
    MDRV_TEST_ASSERT_EQ_U32(5U, r.channel);
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_port_map_uart(MDRV_UART2, MDRV_DIR_TX, &r));
    MDRV_TEST_ASSERT_EQ_U32(7U, r.channel);
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_port_map_uart(MDRV_UART2, MDRV_DIR_RX, &r));
    MDRV_TEST_ASSERT_EQ_U32(6U, r.channel);
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_port_map_uart(MDRV_UART3, MDRV_DIR_TX, &r));
    MDRV_TEST_ASSERT_EQ_U32(2U, r.channel);
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_port_map_uart(MDRV_UART3, MDRV_DIR_RX, &r));
    MDRV_TEST_ASSERT_EQ_U32(3U, r.channel);
    MDRV_TEST_ASSERT_FALSE(mdrv_dma_port_map_uart((mdrv_uart_id_t)4, MDRV_DIR_TX, &r));
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_port_id_valid(MDRV_UART3));
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_port_id_valid((mdrv_uart_id_t)4));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_validate(&cfg));
    cfg.channel = 0U;
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_dma_port_validate(&cfg));
    cfg.channel = 8U;
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_dma_port_validate(&cfg));
#elif defined(T_FAMILY_F4)
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_port_map_uart(MDRV_UART1, MDRV_DIR_TX, &r));
    MDRV_TEST_ASSERT_EQ_U32(MDRV_DMA2, r.ctrl);
    MDRV_TEST_ASSERT_EQ_U32(7U, r.channel);
    MDRV_TEST_ASSERT_EQ_U32(4U, r.request);
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_port_map_uart(MDRV_UART1, MDRV_DIR_RX, &r));
    MDRV_TEST_ASSERT_EQ_U32(2U, r.channel);
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_port_map_uart(MDRV_UART2, MDRV_DIR_TX, &r));
    MDRV_TEST_ASSERT_EQ_U32(MDRV_DMA1, r.ctrl);
    MDRV_TEST_ASSERT_EQ_U32(6U, r.channel);
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_port_map_uart(MDRV_UART2, MDRV_DIR_RX, &r));
    MDRV_TEST_ASSERT_EQ_U32(5U, r.channel);
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_port_map_uart(MDRV_UART6, MDRV_DIR_TX, &r));
    MDRV_TEST_ASSERT_EQ_U32(MDRV_DMA2, r.ctrl);
    MDRV_TEST_ASSERT_EQ_U32(6U, r.channel);
    MDRV_TEST_ASSERT_EQ_U32(5U, r.request);
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_port_map_uart(MDRV_UART6, MDRV_DIR_RX, &r));
    MDRV_TEST_ASSERT_EQ_U32(1U, r.channel);
    MDRV_TEST_ASSERT_FALSE(mdrv_dma_port_map_uart((mdrv_uart_id_t)3, MDRV_DIR_TX, &r));
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_port_id_valid(MDRV_UART6));
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_port_id_valid((mdrv_uart_id_t)3));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_validate(&cfg));
    cfg.request = 8U;
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_dma_port_validate(&cfg));
    cfg.request = 4U;
    cfg.channel = 8U;
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_dma_port_validate(&cfg));
#else
    {
        static const uint8_t k_rx_req[8] = {41U, 43U, 45U, 63U, 65U, 71U, 79U, 81U};
        static const uint8_t k_tx_req[8] = {42U, 44U, 46U, 64U, 66U, 72U, 80U, 82U};
        for (uint32_t i = 0U; i < 8U; i++) {
            mdrv_uart_id_t id = (mdrv_uart_id_t)(i + 1U);
            MDRV_TEST_ASSERT_TRUE(mdrv_dma_port_map_uart(id, MDRV_DIR_TX, &r));
            MDRV_TEST_ASSERT_EQ_U32((i < 4U) ? MDRV_DMA1 : MDRV_DMA2, r.ctrl);
            MDRV_TEST_ASSERT_EQ_U32(((i % 4U) * 2U), r.channel);
            MDRV_TEST_ASSERT_EQ_U32(k_tx_req[i], r.request);
            MDRV_TEST_ASSERT_TRUE(mdrv_dma_port_map_uart(id, MDRV_DIR_RX, &r));
            MDRV_TEST_ASSERT_EQ_U32(((i % 4U) * 2U) + 1U, r.channel);
            MDRV_TEST_ASSERT_EQ_U32(k_rx_req[i], r.request);
        }
    }
    MDRV_TEST_ASSERT_FALSE(mdrv_dma_port_map_uart((mdrv_uart_id_t)0, MDRV_DIR_TX, &r));
    MDRV_TEST_ASSERT_FALSE(mdrv_dma_port_map_uart((mdrv_uart_id_t)9, MDRV_DIR_TX, &r));
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_port_id_valid(MDRV_UART8));
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_port_id_valid((mdrv_uart_id_t)9));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_validate(&cfg));
    cfg.request = 116U;
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_dma_port_validate(&cfg));
    cfg.request = 42U;
    cfg.channel = 8U;
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_dma_port_validate(&cfg));
#endif
    cfg = dma_cfg(false, MDRV_DMA_WIDTH_8, MDRV_DMA_PRIO_MEDIUM);
    cfg.ctrl = (mdrv_dma_ctrl_t)2;
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_dma_port_validate(&cfg));
    cfg = dma_cfg(false, (mdrv_dma_width_t)3, MDRV_DMA_PRIO_MEDIUM);
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_dma_port_validate(&cfg));
    cfg = dma_cfg(false, MDRV_DMA_WIDTH_8, (mdrv_dma_prio_t)4);
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_dma_port_validate(&cfg));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_dma_port_validate(NULL));
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_reg_shim_oob_count());
}

static void test_dma_init_deinit_and_reinit(void) {
    mdrv_dma_port_state_t ps;
    mdrv_dma_config_t cfg = dma_cfg(false, MDRV_DMA_WIDTH_8, MDRV_DMA_PRIO_MEDIUM);

    shadow_reset_attach();
    (void)memset(&ps, 0, sizeof(ps));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_dma_port_init(NULL, &cfg));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_dma_port_init(&ps, NULL));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_init(&ps, &cfg));
    MDRV_TEST_ASSERT_TRUE(shadow_dma_clock_enabled(T_DMA_CTRL_IDX));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(T_DMA_CCR_REG) & T_EN_MASK);
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(T_DMA_COUNT_REG));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(T_DMA_STATUS_REG));
#if defined(T_FAMILY_F4) || defined(T_FAMILY_H7)
    MDRV_TEST_ASSERT_EQ_U32(DMA_SxFCR_FTH_0, reg_read32(T_DMA_FCR_REG) & DMA_SxFCR_FTH_Msk);
#endif
    /* Invalid starts leave the channel disabled. */
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_dma_port_start(&ps, MDRV_DMA_MEM2PERIPH, NULL, 0x100U, 4U));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_dma_port_start(&ps, MDRV_DMA_MEM2PERIPH, &ps, 0x100U, 0U));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG,
                            mdrv_dma_port_start(&ps, (mdrv_dma_dir_t)9, &ps, 0x100U, 4U));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(T_DMA_CCR_REG) & T_EN_MASK);

    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_stop(&ps, 10U));
    mdrv_dma_port_deinit(&ps);
    for (uint32_t i = 0U; i < MDRV_DMA_PORT_STATE_WORDS; i++) {
        MDRV_TEST_ASSERT_EQ_U32(0U, ps.words[i]);
    }
    mdrv_dma_port_deinit(&ps); /* safe on zeroed state */
    mdrv_dma_port_deinit(NULL);

    /* Re-init the same channel after deinit must succeed (EN stays clear). */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_init(&ps, &cfg));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_stop(&ps, 10U));
    mdrv_dma_port_deinit(&ps);
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_reg_shim_oob_count());
}

static void test_dma_start_programming(void) {
    static MDRV_DMA_BUFFER uint8_t buf[16];
    mdrv_dma_port_state_t ps;
    mdrv_dma_config_t cfg = dma_cfg(false, MDRV_DMA_WIDTH_32, MDRV_DMA_PRIO_HIGH);
    mdrv_host_hook_entry_t nvic;

    shadow_reset_attach();
    (void)memset(&ps, 0, sizeof(ps));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_init(&ps, &cfg));
    MDRV_TEST_ASSERT_TRUE(shadow_dma_bind_uart(T_DMA_CTRL_IDX, T_DMA_SLOT_IDX, T_UART_IDX));
    MDRV_TEST_ASSERT_TRUE(shadow_dma_bind_mem(T_DMA_CTRL_IDX, T_DMA_SLOT_IDX, buf, sizeof(buf)));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                            mdrv_dma_port_start(&ps, MDRV_DMA_MEM2PERIPH, buf, 0x100U, 4U));

    uint32_t ctl = reg_read32(T_DMA_CCR_REG);
    MDRV_TEST_ASSERT_TRUE((ctl & T_EN_MASK) != 0U);
    MDRV_TEST_ASSERT_TRUE((ctl & T_MINC_MASK) != 0U);
    MDRV_TEST_ASSERT_TRUE((ctl & T_TCIE_MASK) != 0U);
    MDRV_TEST_ASSERT_TRUE((ctl & T_TEIE_MASK) != 0U);
    MDRV_TEST_ASSERT_TRUE((ctl & T_DMEIE_MASK) == T_DMEIE_MASK);
    MDRV_TEST_ASSERT_EQ_U32(T_DIR_TX, ctl & T_DIR_MASK);
    MDRV_TEST_ASSERT_EQ_U32(2U << T_PSIZE_POS, ctl & T_PSIZE_MASK);
    MDRV_TEST_ASSERT_EQ_U32(2U << T_MSIZE_POS, ctl & T_MSIZE_MASK);
    MDRV_TEST_ASSERT_EQ_U32(2U << T_PL_POS, ctl & T_PL_MASK);
    MDRV_TEST_ASSERT_EQ_U32(4U, reg_read32(T_DMA_COUNT_REG));
    MDRV_TEST_ASSERT_EQ_U32(0x100U, reg_read32(T_DMA_PAR_REG));
    MDRV_TEST_ASSERT_EQ_U32((uint32_t)(uintptr_t)buf, reg_read32(T_DMA_MAR_REG));
#if defined(T_FAMILY_F4)
    MDRV_TEST_ASSERT_EQ_U32(T_DMA_REQUEST << DMA_SxCR_CHSEL_Pos, ctl & DMA_SxCR_CHSEL_Msk);
#elif defined(T_FAMILY_H7)
    MDRV_TEST_ASSERT_EQ_U32(T_DMA_REQUEST, mdrv_shadow_h7_dmamux_req_id(T_DMA_CTRL_IDX, T_DMA_SLOT_IDX));
    MDRV_TEST_ASSERT_TRUE(mdrv_shadow_h7_dma_trbuff_set(T_DMA_CTRL_IDX, T_DMA_SLOT_IDX));
#else
    MDRV_TEST_ASSERT_TRUE((ctl & T_MEM2MEM_MASK) == 0U);
#endif
    MDRV_TEST_ASSERT_TRUE(mdrv_host_hooks_op_count(MDRV_HOST_HOOK_NVIC_ENABLE_IRQ) >= 1U);
    MDRV_TEST_ASSERT_TRUE(mdrv_host_hooks_last_nvic_call(&nvic));
    MDRV_TEST_ASSERT_EQ_U32(T_DMA_IRQN, nvic.irqn);

    /* Width alignment checks (32-bit items need 4-byte alignment). */
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG,
                            mdrv_dma_port_start(&ps, MDRV_DMA_MEM2PERIPH, &buf[1], 0x100U, 4U));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG,
                            mdrv_dma_port_start(&ps, MDRV_DMA_MEM2PERIPH, buf, 0x102U, 4U));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG,
                            mdrv_dma_port_start(&ps, MDRV_DMA_MEM2PERIPH, buf, 0x100U, 0x10000U));

    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_stop(&ps, 10U));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(T_DMA_CCR_REG) & T_EN_MASK);

    /* PERIPH2MEM: DIR = 00 on all families. */
    cfg.width = MDRV_DMA_WIDTH_8;
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_init(&ps, &cfg));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                            mdrv_dma_port_start(&ps, MDRV_DMA_PERIPH2MEM, buf, 0x100U, 4U));
    ctl = reg_read32(T_DMA_CCR_REG);
    MDRV_TEST_ASSERT_EQ_U32(T_DIR_RX, ctl & T_DIR_MASK);
    MDRV_TEST_ASSERT_TRUE((ctl & T_MINC_MASK) != 0U);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_stop(&ps, 10U));

    /* MEM2MEM rules: circular MEM2MEM unsupported everywhere; F4 DMA1 rejects. */
    cfg.circular = true;
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_init(&ps, &cfg));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_UNSUPPORTED,
                            mdrv_dma_port_start(&ps, MDRV_DMA_MEM2MEM, buf, 0x100U, 4U));
    mdrv_dma_port_deinit(&ps);

    cfg.circular = false;
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_init(&ps, &cfg));
#if defined(T_FAMILY_F4)
    cfg.ctrl = MDRV_DMA1;
    cfg.channel = 0U;
    mdrv_dma_port_deinit(&ps);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_init(&ps, &cfg));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_UNSUPPORTED,
                            mdrv_dma_port_start(&ps, MDRV_DMA_MEM2MEM, buf, 0x100U, 4U));
    mdrv_dma_port_deinit(&ps);
    cfg.ctrl = MDRV_DMA2;
    cfg.channel = 7U;
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_init(&ps, &cfg));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_start(&ps, MDRV_DMA_MEM2MEM, buf, 0x100U, 4U));
    ctl = reg_read32(T_DMA_CCR_REG);
    MDRV_TEST_ASSERT_EQ_U32(DMA_SxCR_DIR_1, ctl & T_DIR_MASK);
    MDRV_TEST_ASSERT_TRUE((ctl & T_PINC_MASK) != 0U);
#elif defined(T_FAMILY_F1)
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_start(&ps, MDRV_DMA_MEM2MEM, buf, 0x100U, 4U));
    ctl = reg_read32(T_DMA_CCR_REG);
    MDRV_TEST_ASSERT_TRUE((ctl & T_MEM2MEM_MASK) != 0U);
    MDRV_TEST_ASSERT_TRUE((ctl & T_PINC_MASK) != 0U);
#else
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_start(&ps, MDRV_DMA_MEM2MEM, buf, 0x100U, 4U));
    ctl = reg_read32(T_DMA_CCR_REG);
    MDRV_TEST_ASSERT_EQ_U32(DMA_SxCR_DIR_1, ctl & T_DIR_MASK);
    MDRV_TEST_ASSERT_TRUE((ctl & T_PINC_MASK) != 0U);
#endif
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_stop(&ps, 10U));
    mdrv_dma_port_deinit(&ps);
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_reg_shim_oob_count());
}

#if defined(T_FAMILY_F4) || defined(T_FAMILY_H7)
static void test_dma_fcr_direct_mode(void) {
    mdrv_dma_port_state_t ps;
    mdrv_dma_config_t cfg = dma_cfg(false, MDRV_DMA_WIDTH_8, MDRV_DMA_PRIO_MEDIUM);

    shadow_reset_attach();
    (void)memset(&ps, 0, sizeof(ps));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_init(&ps, &cfg));
    /* RM0383 §9.5.10 / RM0433 §15.5.10: DMDIS=0 enables direct mode;
     * DMDIS=1 disables direct mode (FIFO mode enabled). */
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(T_DMA_FCR_REG) & DMA_SxFCR_DMDIS_Msk);
    MDRV_TEST_ASSERT_EQ_U32(DMA_SxFCR_FTH_0, reg_read32(T_DMA_FCR_REG) & DMA_SxFCR_FTH_Msk);
    mdrv_dma_port_deinit(&ps);
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_reg_shim_oob_count());
}
#endif

static void test_dma_stop_en_clear_bounded(void) {
    static MDRV_DMA_BUFFER uint8_t buf[8];
    mdrv_dma_port_state_t ps;
    mdrv_dma_config_t cfg = dma_cfg(false, MDRV_DMA_WIDTH_8, MDRV_DMA_PRIO_MEDIUM);
    mdrv_status_t dummy = MDRV_OK;

    shadow_reset_attach();
    (void)memset(&ps, 0, sizeof(ps));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_init(&ps, &cfg));
    MDRV_TEST_ASSERT_TRUE(shadow_dma_bind_uart(T_DMA_CTRL_IDX, T_DMA_SLOT_IDX, T_UART_IDX));
    MDRV_TEST_ASSERT_TRUE(shadow_dma_bind_mem(T_DMA_CTRL_IDX, T_DMA_SLOT_IDX, buf, sizeof(buf)));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                            mdrv_dma_port_start(&ps, MDRV_DMA_MEM2PERIPH, buf, 0x100U, 4U));

    /* EN clear delay 2, timeout 10: bounded wait succeeds and clears flags. */
    shadow_dma_set_en_delay(T_DMA_CTRL_IDX, T_DMA_SLOT_IDX, 2U);
    mdrv_test_tick_reset(0U);
    mdrv_test_tick_set_auto_step_ms(1U);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_stop(&ps, 10U));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(T_DMA_CCR_REG) & T_EN_MASK);
    MDRV_TEST_ASSERT_FALSE(mdrv_dma_port_irq_ack(&ps, &dummy));
    MDRV_TEST_ASSERT_TRUE(mdrv_host_hooks_op_count(MDRV_HOST_HOOK_NVIC_DISABLE_IRQ) >= 1U);
    MDRV_TEST_ASSERT_TRUE(mdrv_host_hooks_op_count(MDRV_HOST_HOOK_NVIC_CLEAR_PENDING) >= 1U);

    /* EN stuck longer than timeout: TIMEOUT, channel left enabled. */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                            mdrv_dma_port_start(&ps, MDRV_DMA_MEM2PERIPH, buf, 0x100U, 4U));
    shadow_dma_set_en_delay(T_DMA_CTRL_IDX, T_DMA_SLOT_IDX, 5U);
    mdrv_test_tick_reset(0U);
    mdrv_test_tick_set_auto_step_ms(1U);
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_TIMEOUT, mdrv_dma_port_stop(&ps, 2U));
    MDRV_TEST_ASSERT_TRUE((reg_read32(T_DMA_CCR_REG) & T_EN_MASK) != 0U);
    /* A later stop with enough time completes the delayed disable. */
    mdrv_test_tick_reset(0U);
    mdrv_test_tick_set_auto_step_ms(1U);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_stop(&ps, 10U));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(T_DMA_CCR_REG) & T_EN_MASK);

    mdrv_dma_port_deinit(&ps);
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_reg_shim_oob_count());
}

static void test_dma_irq_ack_flags(void) {
    static MDRV_DMA_BUFFER uint8_t buf[8];
    mdrv_dma_port_state_t ps;
    mdrv_dma_config_t cfg = dma_cfg(false, MDRV_DMA_WIDTH_8, MDRV_DMA_PRIO_MEDIUM);
    mdrv_status_t st = MDRV_OK;

    shadow_reset_attach();
    (void)memset(&ps, 0, sizeof(ps));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_init(&ps, &cfg));
    MDRV_TEST_ASSERT_FALSE(mdrv_dma_port_irq_ack(&ps, NULL));
    MDRV_TEST_ASSERT_FALSE(mdrv_dma_port_irq_ack(&ps, &st)); /* spurious */

    /* HT flag: irq_ack returns false and clears HT only. */
    MDRV_TEST_ASSERT_TRUE(shadow_dma_bind_uart(T_DMA_CTRL_IDX, T_DMA_SLOT_IDX, T_UART_IDX));
    MDRV_TEST_ASSERT_TRUE(shadow_dma_bind_mem(T_DMA_CTRL_IDX, T_DMA_SLOT_IDX, buf, sizeof(buf)));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                            mdrv_dma_port_start(&ps, MDRV_DMA_MEM2PERIPH, buf, 0x100U, 4U));
    MDRV_TEST_ASSERT_TRUE(shadow_dma_step(T_DMA_CTRL_IDX, T_DMA_SLOT_IDX, 2U));
    MDRV_TEST_ASSERT_TRUE((reg_read32(T_DMA_STATUS_REG) & dma_flag_mask(T_DMA_FLAG_HT)) != 0U);
    MDRV_TEST_ASSERT_FALSE(mdrv_dma_port_irq_ack(&ps, &st));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(T_DMA_STATUS_REG) & dma_flag_mask(T_DMA_FLAG_HT));

    /* TC: terminal, returns OK, clears flags and masks the NVIC line. */
    MDRV_TEST_ASSERT_TRUE(shadow_dma_step(T_DMA_CTRL_IDX, T_DMA_SLOT_IDX, 2U));
    MDRV_TEST_ASSERT_TRUE((reg_read32(T_DMA_STATUS_REG) & dma_flag_mask(T_DMA_FLAG_TC)) != 0U);
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_port_irq_ack(&ps, &st));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, st);
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(T_DMA_STATUS_REG) & dma_flag_mask(T_DMA_FLAG_TC));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(T_DMA_CCR_REG) & T_EN_MASK);
    MDRV_TEST_ASSERT_TRUE(mdrv_host_hooks_op_count(MDRV_HOST_HOOK_NVIC_DISABLE_IRQ) >= 1U);
    mdrv_dma_port_deinit(&ps);

    /* Circular wrap TC: non-terminal, flags cleared, channel stays enabled. */
    cfg.circular = true;
    (void)memset(&ps, 0, sizeof(ps));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_init(&ps, &cfg));
    MDRV_TEST_ASSERT_TRUE(shadow_dma_bind_uart(T_DMA_CTRL_IDX, T_DMA_SLOT_IDX, T_UART_IDX));
    MDRV_TEST_ASSERT_TRUE(shadow_dma_bind_mem(T_DMA_CTRL_IDX, T_DMA_SLOT_IDX, buf, sizeof(buf)));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                            mdrv_dma_port_start(&ps, MDRV_DMA_MEM2PERIPH, buf, 0x100U, 4U));
    MDRV_TEST_ASSERT_TRUE(shadow_dma_step(T_DMA_CTRL_IDX, T_DMA_SLOT_IDX, 4U));
    MDRV_TEST_ASSERT_TRUE((reg_read32(T_DMA_STATUS_REG) & dma_flag_mask(T_DMA_FLAG_TC)) != 0U);
    MDRV_TEST_ASSERT_FALSE(mdrv_dma_port_irq_ack(&ps, &st));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(T_DMA_STATUS_REG) & dma_flag_mask(T_DMA_FLAG_TC));
    MDRV_TEST_ASSERT_TRUE((reg_read32(T_DMA_CCR_REG) & T_EN_MASK) != 0U);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_stop(&ps, 10U));
    mdrv_dma_port_deinit(&ps);

    /* Error: terminal MDRV_ERR_DMA, flags cleared, channel disabled. */
    cfg.circular = false;
    (void)memset(&ps, 0, sizeof(ps));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_init(&ps, &cfg));
    MDRV_TEST_ASSERT_TRUE(shadow_dma_bind_uart(T_DMA_CTRL_IDX, T_DMA_SLOT_IDX, T_UART_IDX));
    MDRV_TEST_ASSERT_TRUE(shadow_dma_bind_mem(T_DMA_CTRL_IDX, T_DMA_SLOT_IDX, buf, sizeof(buf)));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                            mdrv_dma_port_start(&ps, MDRV_DMA_MEM2PERIPH, buf, 0x100U, 4U));
    MDRV_TEST_ASSERT_TRUE(shadow_dma_inject_error(T_DMA_CTRL_IDX, T_DMA_SLOT_IDX));
    MDRV_TEST_ASSERT_TRUE((reg_read32(T_DMA_STATUS_REG) & dma_flag_mask(T_DMA_FLAG_TE)) != 0U);
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_port_irq_ack(&ps, &st));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_DMA, st);
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(T_DMA_STATUS_REG) & dma_flag_mask(T_DMA_FLAG_TE));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(T_DMA_CCR_REG) & T_EN_MASK);
    mdrv_dma_port_deinit(&ps);
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_reg_shim_oob_count());
}

/* ------------------------------------------------------------ UART tests */
static void check_format(mdrv_uart_format_t fmt) {
    mdrv_uart_config_t cfg;
    mdrv_uart_baud_t baud = uart_baud_115200();
    mdrv_uart_port_state_t ps;

    shadow_reset_attach();
    (void)memset(&ps, 0, sizeof(ps));
    uart_cfg_default(&cfg, fmt);
    mdrv_status_t st = mdrv_uart_port_init(&ps, T_UART, &cfg, &baud);
    if (!format_supported_expected(fmt)) {
        MDRV_TEST_ASSERT_STATUS(MDRV_ERR_UNSUPPORTED, st);
        MDRV_TEST_ASSERT_FALSE(shadow_uart_clock_enabled(T_UART_IDX));
        MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_reg_shim_oob_count());
        return;
    }
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, st);
    MDRV_TEST_ASSERT_TRUE(shadow_uart_clock_enabled(T_UART_IDX));
    uint32_t cr1 = reg_read32(&T_USART->CR1);
    MDRV_TEST_ASSERT_EQ_U32(USART_CR1_UE | USART_CR1_TE | USART_CR1_RE,
                            cr1 & (USART_CR1_UE | USART_CR1_TE | USART_CR1_RE));
#if defined(T_FAMILY_H7)
    uint32_t fmt_mask = USART_CR1_M0 | USART_CR1_M1 | USART_CR1_PS | USART_CR1_PCE;
#else
    uint32_t fmt_mask = USART_CR1_M | USART_CR1_PS | USART_CR1_PCE;
#endif
    MDRV_TEST_ASSERT_EQ_U32(format_bits_expected(fmt), cr1 & fmt_mask);
    uint32_t cr2 = reg_read32(&T_USART->CR2);
    MDRV_TEST_ASSERT_EQ_U32((fmt == MDRV_UART_FMT_8N2) ? USART_CR2_STOP_1 : 0U,
                            cr2 & USART_CR2_STOP_Msk);
    MDRV_TEST_ASSERT_EQ_U32(625U, reg_read32(&T_USART->BRR));
#if defined(T_FAMILY_H7)
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&T_USART->PRESC) & USART_PRESC_PRESCALER_Msk);
    MDRV_TEST_ASSERT_EQ_U32(0U, shadow_uart_presc_while_enabled(T_UART_IDX));
#endif
    MDRV_TEST_ASSERT_EQ_U32(0U, shadow_uart_brr_while_enabled(T_UART_IDX));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&T_USART->CR3));
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_reg_shim_oob_count());

    mdrv_uart_port_deinit(&ps);
    MDRV_TEST_ASSERT_FALSE(shadow_uart_clock_enabled(T_UART_IDX));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&T_USART->CR1));
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_reg_shim_oob_count());
}

#define DEFINE_FORMAT_TEST(name) \
    static void test_format_##name(void) { check_format(MDRV_UART_FMT_##name); }
DEFINE_FORMAT_TEST(8N1)
DEFINE_FORMAT_TEST(8E1)
DEFINE_FORMAT_TEST(8O1)
DEFINE_FORMAT_TEST(8N2)
DEFINE_FORMAT_TEST(7N1)
DEFINE_FORMAT_TEST(7E1)
DEFINE_FORMAT_TEST(7O1)
DEFINE_FORMAT_TEST(9N1)
DEFINE_FORMAT_TEST(9E1)
DEFINE_FORMAT_TEST(9O1)

static void test_uart_init_validation_and_clock(void) {
    mdrv_uart_config_t cfg;
    mdrv_uart_baud_t baud = uart_baud_115200();
    mdrv_uart_port_state_t ps;

    shadow_reset_attach();
    (void)memset(&ps, 0, sizeof(ps));
    uart_cfg_default(&cfg, MDRV_UART_FMT_8N1);

    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_uart_port_init(NULL, T_UART, &cfg, &baud));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_uart_port_init(&ps, T_UART, NULL, &baud));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_uart_port_init(&ps, T_UART, &cfg, NULL));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG,
                            mdrv_uart_port_init(&ps, (mdrv_uart_id_t)9, &cfg, &baud));
    MDRV_TEST_ASSERT_FALSE(shadow_uart_clock_enabled(T_UART_IDX));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&T_USART->CR1));
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_reg_shim_oob_count());

    /* format_supported matches the per-family contract for every format. */
    static const mdrv_uart_format_t k_formats[] = {
        MDRV_UART_FMT_8N1, MDRV_UART_FMT_8E1, MDRV_UART_FMT_8O1, MDRV_UART_FMT_8N2,
        MDRV_UART_FMT_7N1, MDRV_UART_FMT_7E1, MDRV_UART_FMT_7O1, MDRV_UART_FMT_9N1,
        MDRV_UART_FMT_9E1, MDRV_UART_FMT_9O1,
    };
    for (size_t i = 0U; i < (sizeof(k_formats) / sizeof(k_formats[0])); i++) {
        MDRV_TEST_ASSERT_EQ_I32((int32_t)format_supported_expected(k_formats[i]),
                                (int32_t)mdrv_uart_port_format_supported(k_formats[i]));
    }
#if defined(T_FAMILY_F1)
    MDRV_TEST_ASSERT_EQ_U32(72000000U, mdrv_uart_port_clock_hz(T_UART));
#elif defined(T_FAMILY_F4)
    MDRV_TEST_ASSERT_EQ_U32(100000000U, mdrv_uart_port_clock_hz(T_UART));
#else
    MDRV_TEST_ASSERT_EQ_U32(120000000U, mdrv_uart_port_clock_hz(T_UART));
#endif
    MDRV_TEST_ASSERT_EQ_U32(0U, mdrv_uart_port_clock_hz((mdrv_uart_id_t)9));
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_port_id_valid((mdrv_uart_id_t)0));
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_port_id_valid((mdrv_uart_id_t)9));
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_port_id_valid(T_UART));
}

static void test_uart_status_clear_and_tx(void) {
    static uint8_t tx_cap[4];
    mdrv_uart_config_t cfg;
    mdrv_uart_baud_t baud = uart_baud_115200();
    mdrv_uart_port_state_t ps;
    const uint32_t err_mask = MDRV_UART_PSTAT_PE | MDRV_UART_PSTAT_FE | MDRV_UART_PSTAT_NE |
                              MDRV_UART_PSTAT_ORE;

    shadow_reset_attach();
    (void)memset(&ps, 0, sizeof(ps));
    uart_cfg_default(&cfg, MDRV_UART_FMT_8N1);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_port_init(&ps, T_UART, &cfg, &baud));

    uint32_t p = mdrv_uart_port_status(&ps);
    MDRV_TEST_ASSERT_TRUE((p & MDRV_UART_PSTAT_TXE) != 0U);

    mdrv_uart_port_tx_put(&ps, 0x41U);
    const mdrv_shadow_uart_ctl_t *ctl = shadow_uart_ctl(T_UART_IDX);
    MDRV_TEST_ASSERT_EQ_SIZE(1U, mdrv_shadow_uart_tx_copy(ctl, tx_cap, sizeof(tx_cap)));
    MDRV_TEST_ASSERT_EQ_U32(0x41U, tx_cap[0]);
    p = mdrv_uart_port_status(&ps);
    MDRV_TEST_ASSERT_TRUE((p & MDRV_UART_PSTAT_TXE) != 0U);
    MDRV_TEST_ASSERT_TRUE((p & MDRV_UART_PSTAT_TC) != 0U);

    MDRV_TEST_ASSERT_TRUE(shadow_uart_inject_rx(T_UART_IDX, 0x5AU, MDRV_SHADOW_ERR_FE));
    p = mdrv_uart_port_status(&ps);
    MDRV_TEST_ASSERT_TRUE((p & MDRV_UART_PSTAT_RXNE) != 0U);
    MDRV_TEST_ASSERT_TRUE((p & MDRV_UART_PSTAT_FE) != 0U);
    MDRV_TEST_ASSERT_EQ_U32(0x5AU, mdrv_uart_port_rx_get(&ps));
    p = mdrv_uart_port_status(&ps);
    MDRV_TEST_ASSERT_EQ_U32(0U, p & MDRV_UART_PSTAT_RXNE);
#if defined(T_FAMILY_H7)
    /* v2: reading RDR does not clear FE; ICR write-1-to-clear does. */
    MDRV_TEST_ASSERT_TRUE((p & MDRV_UART_PSTAT_FE) != 0U);
    mdrv_uart_port_clear_flags(&ps, MDRV_UART_PSTAT_FE);
    MDRV_TEST_ASSERT_EQ_U32(0U, mdrv_uart_port_status(&ps) & MDRV_UART_PSTAT_FE);
#else
    /* v1: SR-then-DR read clears FE together with RXNE. */
    MDRV_TEST_ASSERT_EQ_U32(0U, p & MDRV_UART_PSTAT_FE);
#endif

    MDRV_TEST_ASSERT_TRUE(shadow_uart_inject_ore(T_UART_IDX));
    MDRV_TEST_ASSERT_TRUE(shadow_uart_inject_idle(T_UART_IDX));
    p = mdrv_uart_port_status(&ps);
    MDRV_TEST_ASSERT_TRUE((p & MDRV_UART_PSTAT_ORE) != 0U);
    MDRV_TEST_ASSERT_TRUE((p & MDRV_UART_PSTAT_IDLE) != 0U);
    mdrv_uart_port_clear_flags(&ps, err_mask | MDRV_UART_PSTAT_IDLE);
    p = mdrv_uart_port_status(&ps);
    MDRV_TEST_ASSERT_EQ_U32(0U, p & (err_mask | MDRV_UART_PSTAT_IDLE));

    /* TC clear keeps TXE set. */
    mdrv_uart_port_clear_flags(&ps, MDRV_UART_PSTAT_TC);
    p = mdrv_uart_port_status(&ps);
    MDRV_TEST_ASSERT_EQ_U32(0U, p & MDRV_UART_PSTAT_TC);
    MDRV_TEST_ASSERT_TRUE((p & MDRV_UART_PSTAT_TXE) != 0U);
    mdrv_uart_port_clear_flags(&ps, 0U); /* no-op */

    mdrv_uart_port_deinit(&ps);
    /* Operations on zeroed state are safe no-ops. */
    MDRV_TEST_ASSERT_EQ_U32(0U, mdrv_uart_port_status(&ps));
    MDRV_TEST_ASSERT_EQ_U32(0U, mdrv_uart_port_rx_get(&ps));
    mdrv_uart_port_tx_put(&ps, 0x55U);
    mdrv_uart_port_clear_flags(&ps, err_mask);
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_reg_shim_oob_count());
}

static void test_uart_irq_dma_control_and_addresses(void) {
    mdrv_uart_config_t cfg;
    mdrv_uart_baud_t baud = uart_baud_115200();
    mdrv_uart_port_state_t ps;
    mdrv_host_hook_entry_t call;

    shadow_reset_attach();
    (void)memset(&ps, 0, sizeof(ps));
    uart_cfg_default(&cfg, MDRV_UART_FMT_8N1);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_port_init(&ps, T_UART, &cfg, &baud));
    mdrv_host_hooks_reset();

    mdrv_uart_port_irq_enable(&ps, true);
    MDRV_TEST_ASSERT_TRUE(mdrv_host_hooks_last_nvic_call(&call));
    MDRV_TEST_ASSERT_EQ_U32(T_UART_IRQN, call.irqn);
    MDRV_TEST_ASSERT_EQ_U32(1U, mdrv_host_hooks_op_count(MDRV_HOST_HOOK_NVIC_ENABLE_IRQ));
    mdrv_uart_port_irq_enable(&ps, false);
    MDRV_TEST_ASSERT_EQ_U32(1U, mdrv_host_hooks_op_count(MDRV_HOST_HOOK_NVIC_DISABLE_IRQ));
    MDRV_TEST_ASSERT_EQ_U32(1U, mdrv_host_hooks_op_count(MDRV_HOST_HOOK_NVIC_CLEAR_PENDING));

    mdrv_uart_port_tx_irq_set(&ps, true, false);
    uint32_t cr1 = reg_read32(&T_USART->CR1);
    MDRV_TEST_ASSERT_TRUE((cr1 & USART_CR1_TXEIE) != 0U);
    MDRV_TEST_ASSERT_EQ_U32(0U, cr1 & USART_CR1_TCIE);
    mdrv_uart_port_tx_irq_set(&ps, false, true);
    cr1 = reg_read32(&T_USART->CR1);
    MDRV_TEST_ASSERT_EQ_U32(0U, cr1 & USART_CR1_TXEIE);
    MDRV_TEST_ASSERT_TRUE((cr1 & USART_CR1_TCIE) != 0U);
    mdrv_uart_port_tx_irq_set(&ps, false, false);
    cr1 = reg_read32(&T_USART->CR1);
    MDRV_TEST_ASSERT_EQ_U32(0U, cr1 & (USART_CR1_TXEIE | USART_CR1_TCIE));

    mdrv_uart_port_rx_irq_set(&ps, true, true);
    cr1 = reg_read32(&T_USART->CR1);
    MDRV_TEST_ASSERT_TRUE((cr1 & USART_CR1_RXNEIE) != 0U);
    MDRV_TEST_ASSERT_TRUE((cr1 & USART_CR1_PEIE) != 0U);
    MDRV_TEST_ASSERT_TRUE((reg_read32(&T_USART->CR3) & USART_CR3_EIE) != 0U);
    mdrv_uart_port_rx_irq_set(&ps, false, false);
    cr1 = reg_read32(&T_USART->CR1);
    MDRV_TEST_ASSERT_EQ_U32(0U, cr1 & (USART_CR1_RXNEIE | USART_CR1_PEIE));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&T_USART->CR3) & USART_CR3_EIE);

    mdrv_uart_port_dma_set(&ps, true, false);
    MDRV_TEST_ASSERT_EQ_U32(USART_CR3_DMAT, reg_read32(&T_USART->CR3) & (USART_CR3_DMAT | USART_CR3_DMAR));
    mdrv_uart_port_dma_set(&ps, false, true);
    MDRV_TEST_ASSERT_EQ_U32(USART_CR3_DMAR, reg_read32(&T_USART->CR3) & (USART_CR3_DMAT | USART_CR3_DMAR));
    mdrv_uart_port_dma_set(&ps, true, true);
    MDRV_TEST_ASSERT_EQ_U32(USART_CR3_DMAT | USART_CR3_DMAR,
                            reg_read32(&T_USART->CR3) & (USART_CR3_DMAT | USART_CR3_DMAR));
    mdrv_uart_port_dma_set(&ps, false, false);
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&T_USART->CR3) & (USART_CR3_DMAT | USART_CR3_DMAR));

    uint32_t tx_addr = mdrv_uart_port_dma_addr(&ps, MDRV_DIR_TX);
    uint32_t rx_addr = mdrv_uart_port_dma_addr(&ps, MDRV_DIR_RX);
#if defined(T_FAMILY_H7)
    MDRV_TEST_ASSERT_EQ_U32((uint32_t)(uintptr_t)&T_USART->TDR, tx_addr);
    MDRV_TEST_ASSERT_EQ_U32((uint32_t)(uintptr_t)&T_USART->RDR, rx_addr);
    MDRV_TEST_ASSERT_TRUE(tx_addr != rx_addr);
#else
    MDRV_TEST_ASSERT_EQ_U32((uint32_t)(uintptr_t)&T_USART->DR, tx_addr);
    MDRV_TEST_ASSERT_EQ_U32((uint32_t)(uintptr_t)&T_USART->DR, rx_addr);
#endif

    mdrv_uart_port_deinit(&ps);
    MDRV_TEST_ASSERT_EQ_U32(0U, mdrv_uart_port_dma_addr(&ps, MDRV_DIR_TX));
    mdrv_uart_port_irq_enable(&ps, true);
    mdrv_uart_port_tx_irq_set(&ps, true, true);
    mdrv_uart_port_rx_irq_set(&ps, true, true);
    mdrv_uart_port_dma_set(&ps, true, true);
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_reg_shim_oob_count());
}

static void test_uart_host_dma_address_safety(void) {
    static MDRV_DMA_BUFFER uint8_t buf[8];
    mdrv_uart_config_t ucfg;
    mdrv_uart_baud_t baud = uart_baud_115200();
    mdrv_uart_port_state_t ups;
    mdrv_dma_port_state_t dps;
    mdrv_dma_config_t dcfg = dma_cfg(false, MDRV_DMA_WIDTH_8, MDRV_DMA_PRIO_MEDIUM);

    shadow_reset_attach();
    (void)memset(&ups, 0, sizeof(ups));
    (void)memset(&dps, 0, sizeof(dps));
    uart_cfg_default(&ucfg, MDRV_UART_FMT_8N1);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_port_init(&ups, T_UART, &ucfg, &baud));
    uint32_t tx_addr = mdrv_uart_port_dma_addr(&ups, MDRV_DIR_TX);
    MDRV_TEST_ASSERT_TRUE(tx_addr != 0U);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_init(&dps, &dcfg));
    MDRV_TEST_ASSERT_TRUE(shadow_dma_bind_uart(T_DMA_CTRL_IDX, T_DMA_SLOT_IDX, T_UART_IDX));
    MDRV_TEST_ASSERT_TRUE(shadow_dma_bind_mem(T_DMA_CTRL_IDX, T_DMA_SLOT_IDX, buf, sizeof(buf)));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                            mdrv_dma_port_start(&dps, MDRV_DMA_MEM2PERIPH, buf, tx_addr, 4U));
    MDRV_TEST_ASSERT_EQ_U32(tx_addr, reg_read32(T_DMA_PAR_REG));
    MDRV_TEST_ASSERT_EQ_U32(0U, mdrv_reg_shim_oob_count());
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_stop(&dps, 10U));
    mdrv_dma_port_deinit(&dps);
    mdrv_uart_port_deinit(&ups);
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_reg_shim_oob_count());
}

static void test_irq_glue_dispatch(void) {
    shadow_reset_attach();
    backend_test_reset_irq_log();

    USART1_IRQHandler();
    MDRV_TEST_ASSERT_EQ_U32(1U, backend_test_uart_irq_count());
    MDRV_TEST_ASSERT_EQ_U32(MDRV_UART1, backend_test_last_uart_id());
#if defined(T_FAMILY_F1)
    USART2_IRQHandler();
    MDRV_TEST_ASSERT_EQ_U32(MDRV_UART2, backend_test_last_uart_id());
    USART3_IRQHandler();
    MDRV_TEST_ASSERT_EQ_U32(MDRV_UART3, backend_test_last_uart_id());
    DMA1_Channel1_IRQHandler();
    MDRV_TEST_ASSERT_EQ_U32(MDRV_DMA1, backend_test_last_dma_ctrl());
    MDRV_TEST_ASSERT_EQ_U32(1U, backend_test_last_dma_channel());
    DMA1_Channel4_IRQHandler();
    MDRV_TEST_ASSERT_EQ_U32(4U, backend_test_last_dma_channel());
    DMA1_Channel7_IRQHandler();
    MDRV_TEST_ASSERT_EQ_U32(7U, backend_test_last_dma_channel());
    MDRV_TEST_ASSERT_EQ_U32(3U, backend_test_dma_irq_count());
#elif defined(T_FAMILY_F4)
    USART2_IRQHandler();
    MDRV_TEST_ASSERT_EQ_U32(MDRV_UART2, backend_test_last_uart_id());
    USART6_IRQHandler();
    MDRV_TEST_ASSERT_EQ_U32(MDRV_UART6, backend_test_last_uart_id());
    MDRV_TEST_ASSERT_EQ_U32(3U, backend_test_uart_irq_count());
    DMA1_Stream0_IRQHandler();
    MDRV_TEST_ASSERT_EQ_U32(MDRV_DMA1, backend_test_last_dma_ctrl());
    MDRV_TEST_ASSERT_EQ_U32(0U, backend_test_last_dma_channel());
    DMA1_Stream7_IRQHandler();
    MDRV_TEST_ASSERT_EQ_U32(MDRV_DMA1, backend_test_last_dma_ctrl());
    MDRV_TEST_ASSERT_EQ_U32(7U, backend_test_last_dma_channel());
    DMA2_Stream0_IRQHandler();
    MDRV_TEST_ASSERT_EQ_U32(MDRV_DMA2, backend_test_last_dma_ctrl());
    MDRV_TEST_ASSERT_EQ_U32(0U, backend_test_last_dma_channel());
    DMA2_Stream7_IRQHandler();
    MDRV_TEST_ASSERT_EQ_U32(MDRV_DMA2, backend_test_last_dma_ctrl());
    MDRV_TEST_ASSERT_EQ_U32(7U, backend_test_last_dma_channel());
    MDRV_TEST_ASSERT_EQ_U32(4U, backend_test_dma_irq_count());
#else
    USART2_IRQHandler();
    MDRV_TEST_ASSERT_EQ_U32(MDRV_UART2, backend_test_last_uart_id());
    USART3_IRQHandler();
    MDRV_TEST_ASSERT_EQ_U32(MDRV_UART3, backend_test_last_uart_id());
    UART4_IRQHandler();
    MDRV_TEST_ASSERT_EQ_U32(MDRV_UART4, backend_test_last_uart_id());
    UART5_IRQHandler();
    MDRV_TEST_ASSERT_EQ_U32(MDRV_UART5, backend_test_last_uart_id());
    USART6_IRQHandler();
    MDRV_TEST_ASSERT_EQ_U32(MDRV_UART6, backend_test_last_uart_id());
    UART7_IRQHandler();
    MDRV_TEST_ASSERT_EQ_U32(MDRV_UART7, backend_test_last_uart_id());
    UART8_IRQHandler();
    MDRV_TEST_ASSERT_EQ_U32(MDRV_UART8, backend_test_last_uart_id());
    MDRV_TEST_ASSERT_EQ_U32(8U, backend_test_uart_irq_count());
    DMA1_Stream0_IRQHandler();
    MDRV_TEST_ASSERT_EQ_U32(MDRV_DMA1, backend_test_last_dma_ctrl());
    MDRV_TEST_ASSERT_EQ_U32(0U, backend_test_last_dma_channel());
    DMA1_Stream7_IRQHandler();
    MDRV_TEST_ASSERT_EQ_U32(MDRV_DMA1, backend_test_last_dma_ctrl());
    MDRV_TEST_ASSERT_EQ_U32(7U, backend_test_last_dma_channel());
    DMA2_Stream0_IRQHandler();
    MDRV_TEST_ASSERT_EQ_U32(MDRV_DMA2, backend_test_last_dma_ctrl());
    MDRV_TEST_ASSERT_EQ_U32(0U, backend_test_last_dma_channel());
    DMA2_Stream7_IRQHandler();
    MDRV_TEST_ASSERT_EQ_U32(MDRV_DMA2, backend_test_last_dma_ctrl());
    MDRV_TEST_ASSERT_EQ_U32(7U, backend_test_last_dma_channel());
    MDRV_TEST_ASSERT_EQ_U32(4U, backend_test_dma_irq_count());
#endif
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_reg_shim_oob_count());
}

#if defined(T_FAMILY_F4)
static void test_uart6_sparse_id(void) {
    mdrv_uart_config_t cfg;
    mdrv_uart_baud_t baud = uart_baud_115200();
    mdrv_uart_port_state_t ps;

    shadow_reset_attach();
    (void)memset(&ps, 0, sizeof(ps));
    uart_cfg_default(&cfg, MDRV_UART_FMT_8N1);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_port_init(&ps, MDRV_UART6, &cfg, &baud));
    MDRV_TEST_ASSERT_TRUE(shadow_uart_clock_enabled(2U));
    MDRV_TEST_ASSERT_FALSE(shadow_uart_clock_enabled(0U));
    MDRV_TEST_ASSERT_TRUE((reg_read32(&USART6->CR1) & USART_CR1_UE) != 0U);
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&USART1->CR1));
    MDRV_TEST_ASSERT_EQ_U32(100000000U, mdrv_uart_port_clock_hz(MDRV_UART6));
    MDRV_TEST_ASSERT_EQ_U32(50000000U, mdrv_uart_port_clock_hz(MDRV_UART2));
    mdrv_uart_port_deinit(&ps);
    MDRV_TEST_ASSERT_FALSE(shadow_uart_clock_enabled(2U));
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_reg_shim_oob_count());
}
#elif defined(T_FAMILY_H7)
static void test_uart_extra_instances(void) {
    static const mdrv_uart_id_t k_ids[8] = {
        MDRV_UART1, MDRV_UART2, MDRV_UART3, MDRV_UART4,
        MDRV_UART5, MDRV_UART6, MDRV_UART7, MDRV_UART8,
    };
    for (uint32_t i = 0U; i < 8U; i++) {
        mdrv_uart_config_t cfg;
        mdrv_uart_baud_t baud = uart_baud_115200();
        mdrv_uart_port_state_t ps;
        shadow_reset_attach();
        (void)memset(&ps, 0, sizeof(ps));
        uart_cfg_default(&cfg, MDRV_UART_FMT_7N1);
        MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_port_init(&ps, k_ids[i], &cfg, &baud));
        MDRV_TEST_ASSERT_TRUE(shadow_uart_clock_enabled(i));
        MDRV_TEST_ASSERT_EQ_U32(120000000U, mdrv_uart_port_clock_hz(k_ids[i]));
        mdrv_uart_port_deinit(&ps);
        MDRV_TEST_ASSERT_FALSE(shadow_uart_clock_enabled(i));
    }
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_reg_shim_oob_count());
}
#else
static void test_uart3_extra_instance(void) {
    mdrv_uart_config_t cfg;
    mdrv_uart_baud_t baud = uart_baud_115200();
    mdrv_uart_port_state_t ps;

    shadow_reset_attach();
    (void)memset(&ps, 0, sizeof(ps));
    uart_cfg_default(&cfg, MDRV_UART_FMT_8E1);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_port_init(&ps, MDRV_UART3, &cfg, &baud));
    MDRV_TEST_ASSERT_TRUE(shadow_uart_clock_enabled(2U));
    MDRV_TEST_ASSERT_FALSE(shadow_uart_clock_enabled(0U));
    MDRV_TEST_ASSERT_TRUE((reg_read32(&USART3->CR1) & USART_CR1_UE) != 0U);
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(&USART1->CR1));
    MDRV_TEST_ASSERT_EQ_U32(36000000U, mdrv_uart_port_clock_hz(MDRV_UART3));
    mdrv_uart_port_deinit(&ps);
    MDRV_TEST_ASSERT_FALSE(shadow_uart_clock_enabled(2U));
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_reg_shim_oob_count());
}
#endif

static void test_uart_init_nvic_enable(void) {
    mdrv_uart_config_t cfg;
    mdrv_uart_baud_t baud = uart_baud_115200();
    mdrv_uart_port_state_t ps;
    mdrv_host_hook_entry_t call;

    shadow_reset_attach();
    (void)memset(&ps, 0, sizeof(ps));
    uart_cfg_default(&cfg, MDRV_UART_FMT_8N1);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_uart_port_init(&ps, T_UART, &cfg, &baud));
    /* uart_port.h contract: init enables the NVIC line. */
    MDRV_TEST_ASSERT_TRUE(mdrv_host_hooks_op_count(MDRV_HOST_HOOK_NVIC_ENABLE_IRQ) >= 1U);
    MDRV_TEST_ASSERT_TRUE(mdrv_host_hooks_last_nvic_call(&call));
    MDRV_TEST_ASSERT_EQ_U32(T_UART_IRQN, call.irqn);
    mdrv_uart_port_deinit(&ps);
    MDRV_TEST_ASSERT_TRUE(mdrv_host_hooks_op_count(MDRV_HOST_HOOK_NVIC_DISABLE_IRQ) >= 1U);
    MDRV_TEST_ASSERT_TRUE(mdrv_host_hooks_op_count(MDRV_HOST_HOOK_NVIC_CLEAR_PENDING) >= 1U);
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_reg_shim_oob_count());
}

int main(void) {
    const mdrv_test_case_t cases[] = {
        {"dma_map_and_validate", test_dma_map_and_validate},
        {"dma_init_deinit_and_reinit", test_dma_init_deinit_and_reinit},
        {"dma_start_programming", test_dma_start_programming},
#if defined(T_FAMILY_F4) || defined(T_FAMILY_H7)
        {"dma_fcr_direct_mode", test_dma_fcr_direct_mode},
#endif
        {"dma_stop_en_clear_bounded", test_dma_stop_en_clear_bounded},
        {"dma_irq_ack_flags", test_dma_irq_ack_flags},
        {"format_8N1", test_format_8N1},
        {"format_8E1", test_format_8E1},
        {"format_8O1", test_format_8O1},
        {"format_8N2", test_format_8N2},
        {"format_7N1", test_format_7N1},
        {"format_7E1", test_format_7E1},
        {"format_7O1", test_format_7O1},
        {"format_9N1", test_format_9N1},
        {"format_9E1", test_format_9E1},
        {"format_9O1", test_format_9O1},
        {"uart_init_validation_and_clock", test_uart_init_validation_and_clock},
        {"uart_init_nvic_enable", test_uart_init_nvic_enable},
        {"uart_status_clear_and_tx", test_uart_status_clear_and_tx},
        {"uart_irq_dma_control_and_addresses", test_uart_irq_dma_control_and_addresses},
        {"uart_host_dma_address_safety", test_uart_host_dma_address_safety},
        {"irq_glue_dispatch", test_irq_glue_dispatch},
#if defined(T_FAMILY_F4)
        {"uart6_sparse_id", test_uart6_sparse_id},
#elif defined(T_FAMILY_H7)
        {"uart_extra_instances", test_uart_extra_instances},
#else
        {"uart3_extra_instance", test_uart3_extra_instance},
#endif
    };
    return mdrv_test_run_all(cases, sizeof(cases) / sizeof(cases[0]), "port_backend");
}
