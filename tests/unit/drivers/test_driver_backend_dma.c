/* test_driver_backend_dma.c — permanent register-level regression tests for
 * the REAL src/port/<family>/dma_<family>.c and dma_map_<family>.c backends,
 * compiled against A3's shadow CMSIS register bank (mdrv_add_backend_test).
 *
 * Complements test_port_backend.c (QA self-test) without repeating its cases:
 *  - validate() is side-effect free (ARG-only contract, dma_port.h);
 *  - init/start await EN=0 with a bounded internal wait before programming
 *    (positive delayed clear and stuck-EN MDRV_ERR_TIMEOUT, channel untouched);
 *  - irq_disable()/deinit() mask NVIC for the exact slot IRQn; deinit leaves
 *    the shared controller clock enabled and the dedicated
 *    mdrv_dma_port_clock_release() hook gates it (last owner);
 *  - two slots on the same controller: deinit/ack/error isolation;
 *  - F4/H7 FCR mode after start: direct mode for peripheral transfers, FIFO
 *    mode for MEM2MEM (RM0383 §9.3.6/§9.5.10, RM0433 §15.3.8/§15.5.10);
 *  - UART route table -> init -> start static selection (CHSEL/DMAMUX/TRBUFF);
 *  - H7 TRBUFF set only for USART/UART request lines (ES0392 §2.20.4).
 */
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "backend_test_support.h"
#include "dma/dma_port.h"
#include "mdrv/board.h"
#include "mdrv/dma.h"
#include "mdrv_host_hooks.h"
#include "mdrv_reg_shim.h"
#include "mdrv_test.h"
#include "reg.h"

#if defined(MDRV_FAMILY_F1) && MDRV_FAMILY_F1
#include "mdrv_shadow_f1.h"
#define TB_A_CI 0U
#define TB_A_SLOT 4U /* DMA1 channel 4: USART1 TX */
#define TB_A_REQ 0U
#define TB_B_CI 0U
#define TB_B_SLOT 2U /* DMA1 channel 2: USART3 TX */
#define TB_B_REQ 0U
#elif defined(MDRV_FAMILY_F4) && MDRV_FAMILY_F4
#include "mdrv_shadow_f4.h"
#define TB_A_CI 1U /* DMA2 */
#define TB_A_SLOT 7U /* DMA2 stream 7: USART1 TX (CHSEL 4) */
#define TB_A_REQ 4U
#define TB_B_CI 1U
#define TB_B_SLOT 0U /* DMA2 stream 0 */
#define TB_B_REQ 4U
#define TB_STREAM 1
#else
#include "mdrv_shadow_h7.h"
#define TB_A_CI 0U /* DMA1 */
#define TB_A_SLOT 0U /* DMA1 stream 0: USART1 TX (DMAMUX 42) */
#define TB_A_REQ 42U
#define TB_B_CI 0U
#define TB_B_SLOT 4U /* DMA1 stream 4 */
#define TB_B_REQ 42U
#define TB_STREAM 1
#define TB_H7 1
#endif

#if defined(__GNUC__) || defined(__clang__)
#define TB_WEAK_HOOK 1
#endif

static MDRV_DMA_BUFFER uint8_t g_buf_a[16];
static MDRV_DMA_BUFFER uint8_t g_buf_b[16];

/* board_tick_ms(), board_periph_clock_hz() and the IRQ dispatcher stubs come
 * from backend_test_support.c (shared with test_port_backend_*). */
static void tb_reset(void) {
    mdrv_reg_shim_reset();
    mdrv_host_hooks_reset();
    backend_test_reset_irq_log();
    mdrv_test_tick_reset(0U);
#if defined(MDRV_FAMILY_F1) && MDRV_FAMILY_F1
    mdrv_shadow_f1_reset();
    mdrv_shadow_f1_attach();
#elif defined(MDRV_FAMILY_F4) && MDRV_FAMILY_F4
    mdrv_shadow_f4_reset();
    mdrv_shadow_f4_attach();
#else
    mdrv_shadow_h7_reset();
    mdrv_shadow_h7_attach();
#endif
}

#if defined(MDRV_FAMILY_F1) && MDRV_FAMILY_F1
#define TB_CTRL_BASE(ci) ((void)(ci), (uintptr_t)DMA1_BASE)
#else
/* Controller base address: F4/H7 have DMA1 (ci 0) and DMA2 (ci 1). */
static uintptr_t tb_ctrl_base(uint32_t ci) {
    return (ci == 0U) ? (uintptr_t)DMA1_BASE : (uintptr_t)DMA2_BASE;
}
#define TB_CTRL_BASE(ci) tb_ctrl_base(ci)
#endif

/* slot: F1 raw channel 1..7; F4/H7 stream 0..7. */
static volatile uint32_t *tb_cr(uint32_t ci, uint32_t slot) {
#if defined(MDRV_FAMILY_F1) && MDRV_FAMILY_F1
    (void)ci;
    return (volatile uint32_t *)(DMA1_BASE + 0x08U + ((uintptr_t)(slot - 1U) * 0x14U) +
                                 offsetof(DMA_Channel_TypeDef, CCR));
#else
    uintptr_t base = TB_CTRL_BASE(ci) + 0x10U + ((uintptr_t)slot * 0x18U);
    return (volatile uint32_t *)(base + offsetof(DMA_Stream_TypeDef, CR));
#endif
}

static volatile uint32_t *tb_ndtr(uint32_t ci, uint32_t slot) {
#if defined(MDRV_FAMILY_F1) && MDRV_FAMILY_F1
    (void)ci;
    return (volatile uint32_t *)(DMA1_BASE + 0x08U + ((uintptr_t)(slot - 1U) * 0x14U) +
                                 offsetof(DMA_Channel_TypeDef, CNDTR));
#else
    uintptr_t base = TB_CTRL_BASE(ci) + 0x10U + ((uintptr_t)slot * 0x18U);
    return (volatile uint32_t *)(base + offsetof(DMA_Stream_TypeDef, NDTR));
#endif
}

static volatile uint32_t *tb_par(uint32_t ci, uint32_t slot) {
#if defined(MDRV_FAMILY_F1) && MDRV_FAMILY_F1
    (void)ci;
    return (volatile uint32_t *)(DMA1_BASE + 0x08U + ((uintptr_t)(slot - 1U) * 0x14U) +
                                 offsetof(DMA_Channel_TypeDef, CPAR));
#else
    uintptr_t base = TB_CTRL_BASE(ci) + 0x10U + ((uintptr_t)slot * 0x18U);
    return (volatile uint32_t *)(base + offsetof(DMA_Stream_TypeDef, PAR));
#endif
}

static volatile uint32_t *tb_mar(uint32_t ci, uint32_t slot) {
#if defined(MDRV_FAMILY_F1) && MDRV_FAMILY_F1
    (void)ci;
    return (volatile uint32_t *)(DMA1_BASE + 0x08U + ((uintptr_t)(slot - 1U) * 0x14U) +
                                 offsetof(DMA_Channel_TypeDef, CMAR));
#else
    uintptr_t base = TB_CTRL_BASE(ci) + 0x10U + ((uintptr_t)slot * 0x18U);
    return (volatile uint32_t *)(base + offsetof(DMA_Stream_TypeDef, M0AR));
#endif
}

#if defined(TB_STREAM)
static volatile uint32_t *tb_fcr(uint32_t ci, uint32_t slot) {
    uintptr_t base = TB_CTRL_BASE(ci) + 0x10U + ((uintptr_t)slot * 0x18U);
    return (volatile uint32_t *)(base + offsetof(DMA_Stream_TypeDef, FCR));
}
#endif

static volatile uint32_t *tb_status(uint32_t ci, uint32_t slot) {
#if defined(MDRV_FAMILY_F1) && MDRV_FAMILY_F1
    (void)ci;
    (void)slot;
    return (volatile uint32_t *)(DMA1_BASE + offsetof(DMA_TypeDef, ISR));
#else
    size_t off = (slot < 4U) ? offsetof(DMA_TypeDef, LISR) : offsetof(DMA_TypeDef, HISR);
    return (volatile uint32_t *)(TB_CTRL_BASE(ci) + off);
#endif
}

static uint32_t tb_en_mask(void) {
#if defined(MDRV_FAMILY_F1) && MDRV_FAMILY_F1
    return (uint32_t)DMA_CCR_EN_Msk;
#else
    return (uint32_t)DMA_SxCR_EN_Msk;
#endif
}

/* Per-slot flag shift: F1 4 bits/channel; F4/H7 0,6,16,22/stream. */
static uint32_t tb_slot_shift(uint32_t ci, uint32_t slot) {
    (void)ci;
#if defined(MDRV_FAMILY_F1) && MDRV_FAMILY_F1
    return (slot - 1U) * 4U;
#else
    static const uint8_t k_shift[4] = {0U, 6U, 16U, 22U};
    return (uint32_t)k_shift[slot & 3U];
#endif
}

static uint32_t tb_tc_mask(uint32_t ci, uint32_t slot) {
    uint32_t shift = tb_slot_shift(ci, slot);
#if defined(MDRV_FAMILY_F1) && MDRV_FAMILY_F1
    return (uint32_t)(DMA_ISR_TCIF1_Msk << shift);
#else
    return (uint32_t)(1UL << (5U + shift)); /* TCIF: bit 5 in LISR/HISR */
#endif
}

static uint32_t tb_ht_mask(uint32_t ci, uint32_t slot) {
    uint32_t shift = tb_slot_shift(ci, slot);
#if defined(MDRV_FAMILY_F1) && MDRV_FAMILY_F1
    return (uint32_t)(DMA_ISR_HTIF1_Msk << shift);
#else
    return (uint32_t)(1UL << (4U + shift)); /* HTIF: bit 4 */
#endif
}

static uint32_t tb_te_mask(uint32_t ci, uint32_t slot) {
    uint32_t shift = tb_slot_shift(ci, slot);
#if defined(MDRV_FAMILY_F1) && MDRV_FAMILY_F1
    return (uint32_t)(DMA_ISR_TEIF1_Msk << shift);
#else
    return (uint32_t)(1UL << (3U + shift)); /* TEIF: bit 3 */
#endif
}

static uint32_t tb_all_flags(uint32_t ci, uint32_t slot) {
    return tb_tc_mask(ci, slot) | tb_ht_mask(ci, slot) | tb_te_mask(ci, slot);
}

static bool tb_clock_enabled(uint32_t ci) {
#if defined(MDRV_FAMILY_F1) && MDRV_FAMILY_F1
    (void)ci;
    return mdrv_shadow_f1_dma1_clock_enabled();
#elif defined(MDRV_FAMILY_F4) && MDRV_FAMILY_F4
    return mdrv_shadow_f4_dma_clock_enabled(ci);
#else
    return mdrv_shadow_h7_dma_clock_enabled(ci);
#endif
}

static uint32_t tb_irqn(uint32_t ci, uint32_t slot) {
#if defined(MDRV_FAMILY_F1) && MDRV_FAMILY_F1
    static const uint8_t k_irqn[7] = {
        (uint8_t)DMA1_Channel1_IRQn, (uint8_t)DMA1_Channel2_IRQn, (uint8_t)DMA1_Channel3_IRQn,
        (uint8_t)DMA1_Channel4_IRQn, (uint8_t)DMA1_Channel5_IRQn, (uint8_t)DMA1_Channel6_IRQn,
        (uint8_t)DMA1_Channel7_IRQn,
    };
    (void)ci;
    return (uint32_t)k_irqn[slot - 1U];
#else
    static const uint8_t k_dma1[8] = {
        (uint8_t)DMA1_Stream0_IRQn, (uint8_t)DMA1_Stream1_IRQn, (uint8_t)DMA1_Stream2_IRQn,
        (uint8_t)DMA1_Stream3_IRQn, (uint8_t)DMA1_Stream4_IRQn, (uint8_t)DMA1_Stream5_IRQn,
        (uint8_t)DMA1_Stream6_IRQn, (uint8_t)DMA1_Stream7_IRQn,
    };
    static const uint8_t k_dma2[8] = {
        (uint8_t)DMA2_Stream0_IRQn, (uint8_t)DMA2_Stream1_IRQn, (uint8_t)DMA2_Stream2_IRQn,
        (uint8_t)DMA2_Stream3_IRQn, (uint8_t)DMA2_Stream4_IRQn, (uint8_t)DMA2_Stream5_IRQn,
        (uint8_t)DMA2_Stream6_IRQn, (uint8_t)DMA2_Stream7_IRQn,
    };
    return (uint32_t)((ci == 0U) ? k_dma1[slot] : k_dma2[slot]);
#endif
}

static bool tb_bind_mem(uint32_t ci, uint32_t slot, uint8_t *buf, size_t len) {
#if defined(MDRV_FAMILY_F1) && MDRV_FAMILY_F1
    (void)ci;
    return mdrv_shadow_f1_dma_bind_mem(slot - 1U, buf, len);
#elif defined(MDRV_FAMILY_F4) && MDRV_FAMILY_F4
    return mdrv_shadow_f4_dma_bind_mem(ci, slot, buf, len);
#else
    return mdrv_shadow_h7_dma_bind_mem(ci, slot, buf, len);
#endif
}

static bool tb_bind_uart(uint32_t ci, uint32_t slot, uint32_t uart_idx) {
#if defined(MDRV_FAMILY_F1) && MDRV_FAMILY_F1
    (void)ci;
    return mdrv_shadow_f1_dma_bind_uart(slot - 1U, uart_idx);
#elif defined(MDRV_FAMILY_F4) && MDRV_FAMILY_F4
    return mdrv_shadow_f4_dma_bind_uart(ci, slot, uart_idx);
#else
    return mdrv_shadow_h7_dma_bind_uart(ci, slot, uart_idx);
#endif
}

static bool tb_step(uint32_t ci, uint32_t slot, size_t bytes) {
#if defined(MDRV_FAMILY_F1) && MDRV_FAMILY_F1
    (void)ci;
    return mdrv_shadow_f1_dma_step(slot - 1U, bytes);
#elif defined(MDRV_FAMILY_F4) && MDRV_FAMILY_F4
    return mdrv_shadow_f4_dma_step(ci, slot, bytes);
#else
    return mdrv_shadow_h7_dma_step(ci, slot, bytes);
#endif
}

static void tb_set_en_delay(uint32_t ci, uint32_t slot, uint32_t polls) {
#if defined(MDRV_FAMILY_F1) && MDRV_FAMILY_F1
    (void)ci;
    mdrv_shadow_f1_dma_set_en_clear_delay(slot - 1U, polls);
#elif defined(MDRV_FAMILY_F4) && MDRV_FAMILY_F4
    mdrv_shadow_f4_dma_set_en_clear_delay(ci, slot, polls);
#else
    mdrv_shadow_h7_dma_set_en_clear_delay(ci, slot, polls);
#endif
}

static bool tb_inject_te(uint32_t ci, uint32_t slot) {
#if defined(MDRV_FAMILY_F1) && MDRV_FAMILY_F1
    (void)ci;
    return mdrv_shadow_f1_dma_inject_error(slot - 1U);
#elif defined(MDRV_FAMILY_F4) && MDRV_FAMILY_F4
    return mdrv_shadow_f4_dma_inject_error(ci, slot, (1U << 3U));
#else
    return mdrv_shadow_h7_dma_inject_error(ci, slot, (1U << 3U));
#endif
}

static mdrv_dma_config_t tb_cfg(uint32_t ci, uint32_t slot, uint32_t req, bool circular) {
    mdrv_dma_config_t cfg = MDRV_DMA_CONFIG_DEFAULT;
    cfg.ctrl = (mdrv_dma_ctrl_t)ci;
    cfg.channel = (uint8_t)slot;
    cfg.request = (uint8_t)req;
    cfg.width = MDRV_DMA_WIDTH_8;
    cfg.priority = MDRV_DMA_PRIO_MEDIUM;
    cfg.circular = circular;
    return cfg;
}

static void tb_expect_words_zero(const mdrv_dma_port_state_t *ps) {
    for (uint32_t i = 0U; i < MDRV_DMA_PORT_STATE_WORDS; i++) {
        MDRV_TEST_ASSERT_EQ_U32(0U, ps->words[i]);
    }
}

static void test_dma_validate_no_side_effects(void) {
    mdrv_dma_port_state_t ps;
    mdrv_dma_config_t good = tb_cfg(TB_A_CI, TB_A_SLOT, TB_A_REQ, false);
    mdrv_dma_config_t bad = good;

    bad.channel = (uint8_t)200U;
    tb_reset();
    (void)memset(&ps, 0, sizeof(ps));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_validate(&good));
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_reg_shim_log_count());
    MDRV_TEST_ASSERT_FALSE(tb_clock_enabled(TB_A_CI));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_dma_port_validate(NULL));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_dma_port_validate(&bad));
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_reg_shim_log_count());
    /* Invalid config fails before enabling the shared clock or writing state. */
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_ARG, mdrv_dma_port_init(&ps, &bad));
    MDRV_TEST_ASSERT_FALSE(tb_clock_enabled(TB_A_CI));
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_reg_shim_log_count());
    tb_expect_words_zero(&ps);
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_reg_shim_oob_count());
}

static void test_dma_init_en_wait_bounded(void) {
    mdrv_dma_port_state_t ps0;
    mdrv_dma_port_state_t ps1;
    mdrv_dma_config_t cfg = tb_cfg(TB_A_CI, TB_A_SLOT, TB_A_REQ, false);

    tb_reset();
    (void)memset(&ps0, 0, sizeof(ps0));
    (void)memset(&ps1, 0, sizeof(ps1));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_init(&ps0, &cfg));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                            mdrv_dma_port_start(&ps0, MDRV_DMA_MEM2PERIPH, g_buf_a, 0x1000U, 4U));
    MDRV_TEST_ASSERT_TRUE((reg_read32(tb_cr(TB_A_CI, TB_A_SLOT)) & tb_en_mask()) != 0U);
    /* EN clears after 2 polls; tick is frozen so a tick-based bound never
     * expires while the backend polls CR until EN reads 0. */
    tb_set_en_delay(TB_A_CI, TB_A_SLOT, 2U);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_init(&ps1, &cfg));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(tb_cr(TB_A_CI, TB_A_SLOT)) & tb_en_mask());
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(tb_status(TB_A_CI, TB_A_SLOT)) &
                                    tb_all_flags(TB_A_CI, TB_A_SLOT));
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_reg_shim_oob_count());
}

static void test_dma_init_en_timeout(void) {
    mdrv_dma_port_state_t ps0;
    mdrv_dma_port_state_t ps1;
    mdrv_dma_config_t old_cfg = tb_cfg(TB_A_CI, TB_A_SLOT, TB_A_REQ, false);
    mdrv_dma_config_t new_cfg = old_cfg;
    uint32_t old_cr;
    uint32_t after;

#if defined(TB_STREAM)
    new_cfg.request = (uint8_t)(TB_A_REQ + 1U);
#endif
    tb_reset();
    (void)memset(&ps0, 0, sizeof(ps0));
    (void)memset(&ps1, 0, sizeof(ps1));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_init(&ps0, &old_cfg));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                            mdrv_dma_port_start(&ps0, MDRV_DMA_MEM2PERIPH, g_buf_a, 0x1000U, 4U));
    old_cr = reg_read32(tb_cr(TB_A_CI, TB_A_SLOT));
    MDRV_TEST_ASSERT_TRUE((old_cr & tb_en_mask()) != 0U);
    tb_set_en_delay(TB_A_CI, TB_A_SLOT, 0x00100000U);
    mdrv_test_tick_reset(0U);
    mdrv_test_tick_set_auto_step_ms(1U);
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_TIMEOUT, mdrv_dma_port_init(&ps1, &new_cfg));
    after = reg_read32(tb_cr(TB_A_CI, TB_A_SLOT));
    MDRV_TEST_ASSERT_TRUE((after & tb_en_mask()) != 0U);
    /* Channel was not reprogrammed while EN stayed set. */
    MDRV_TEST_ASSERT_EQ_U32(old_cr & ~tb_en_mask(), after & ~tb_en_mask());
#if defined(TB_H7)
    MDRV_TEST_ASSERT_EQ_U32(TB_A_REQ, mdrv_shadow_h7_dmamux_req_id(TB_A_CI, TB_A_SLOT));
#endif
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_reg_shim_oob_count());
}

static void test_dma_start_en_wait_bounded(void) {
    mdrv_dma_port_state_t ps;
    mdrv_dma_config_t cfg = tb_cfg(TB_A_CI, TB_A_SLOT, TB_A_REQ, false);

    tb_reset();
    (void)memset(&ps, 0, sizeof(ps));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_init(&ps, &cfg));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                            mdrv_dma_port_start(&ps, MDRV_DMA_MEM2PERIPH, g_buf_a, 0x1000U, 8U));
    tb_set_en_delay(TB_A_CI, TB_A_SLOT, 2U);
    /* Frozen tick: start must poll EN=0 before reprogramming PAR/NDTR. */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                            mdrv_dma_port_start(&ps, MDRV_DMA_MEM2PERIPH, g_buf_b, 0x2000U, 16U));
    MDRV_TEST_ASSERT_EQ_U32(16U, reg_read32(tb_ndtr(TB_A_CI, TB_A_SLOT)));
    MDRV_TEST_ASSERT_EQ_U32(0x2000U, reg_read32(tb_par(TB_A_CI, TB_A_SLOT)));
    MDRV_TEST_ASSERT_EQ_U32((uint32_t)(uintptr_t)g_buf_b,
                            reg_read32(tb_mar(TB_A_CI, TB_A_SLOT)));
    MDRV_TEST_ASSERT_TRUE((reg_read32(tb_cr(TB_A_CI, TB_A_SLOT)) & tb_en_mask()) != 0U);
    tb_set_en_delay(TB_A_CI, TB_A_SLOT, 0U);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_stop(&ps, 10U));
    mdrv_dma_port_deinit(&ps);
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_reg_shim_oob_count());
}

static void test_dma_start_en_timeout(void) {
    mdrv_dma_port_state_t ps;
    mdrv_dma_config_t cfg = tb_cfg(TB_A_CI, TB_A_SLOT, TB_A_REQ, false);
    uint32_t old_par;
    uint32_t old_mar;
    uint32_t old_ndtr;
    uint32_t old_cr;
    uint32_t after;

    tb_reset();
    (void)memset(&ps, 0, sizeof(ps));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_init(&ps, &cfg));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                            mdrv_dma_port_start(&ps, MDRV_DMA_MEM2PERIPH, g_buf_a, 0x1000U, 8U));
    old_par = reg_read32(tb_par(TB_A_CI, TB_A_SLOT));
    old_mar = reg_read32(tb_mar(TB_A_CI, TB_A_SLOT));
    old_ndtr = reg_read32(tb_ndtr(TB_A_CI, TB_A_SLOT));
    old_cr = reg_read32(tb_cr(TB_A_CI, TB_A_SLOT));
    tb_set_en_delay(TB_A_CI, TB_A_SLOT, 0x00100000U);
    mdrv_test_tick_reset(0U);
    mdrv_test_tick_set_auto_step_ms(1U);
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_TIMEOUT,
                            mdrv_dma_port_start(&ps, MDRV_DMA_MEM2PERIPH, g_buf_b, 0x2000U, 16U));
    MDRV_TEST_ASSERT_EQ_U32(old_par, reg_read32(tb_par(TB_A_CI, TB_A_SLOT)));
    MDRV_TEST_ASSERT_EQ_U32(old_mar, reg_read32(tb_mar(TB_A_CI, TB_A_SLOT)));
    MDRV_TEST_ASSERT_EQ_U32(old_ndtr, reg_read32(tb_ndtr(TB_A_CI, TB_A_SLOT)));
    after = reg_read32(tb_cr(TB_A_CI, TB_A_SLOT));
    MDRV_TEST_ASSERT_TRUE((after & tb_en_mask()) != 0U);
    MDRV_TEST_ASSERT_EQ_U32(old_cr & ~tb_en_mask(), after & ~tb_en_mask());
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_reg_shim_oob_count());
}

static void test_dma_irq_disable_and_deinit_cleanup(void) {
    mdrv_dma_port_state_t ps;
    mdrv_dma_config_t cfg = tb_cfg(TB_A_CI, TB_A_SLOT, TB_A_REQ, false);
    mdrv_host_hook_entry_t call;
    uint32_t irqn = tb_irqn(TB_A_CI, TB_A_SLOT);

    tb_reset();
    (void)memset(&ps, 0, sizeof(ps));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_init(&ps, &cfg));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                            mdrv_dma_port_start(&ps, MDRV_DMA_MEM2PERIPH, g_buf_a, 0x1000U, 4U));

    mdrv_host_hooks_reset();
    mdrv_dma_port_irq_disable(&ps);
    MDRV_TEST_ASSERT_TRUE(mdrv_host_hooks_last_nvic_call(&call));
    MDRV_TEST_ASSERT_EQ_U32(irqn, call.irqn);
    MDRV_TEST_ASSERT_TRUE(mdrv_host_hooks_op_count(MDRV_HOST_HOOK_NVIC_DISABLE_IRQ) >= 1U);
    MDRV_TEST_ASSERT_TRUE(mdrv_host_hooks_op_count(MDRV_HOST_HOOK_NVIC_CLEAR_PENDING) >= 1U);
    /* irq_disable only masks the NVIC line; the channel stays enabled. */
    MDRV_TEST_ASSERT_TRUE((reg_read32(tb_cr(TB_A_CI, TB_A_SLOT)) & tb_en_mask()) != 0U);

    mdrv_host_hooks_reset();
    mdrv_dma_port_deinit(&ps);
    tb_expect_words_zero(&ps);
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(tb_cr(TB_A_CI, TB_A_SLOT)) & tb_en_mask());
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(tb_status(TB_A_CI, TB_A_SLOT)) &
                                    tb_all_flags(TB_A_CI, TB_A_SLOT));
    MDRV_TEST_ASSERT_TRUE(mdrv_host_hooks_last_nvic_call(&call));
    MDRV_TEST_ASSERT_EQ_U32(irqn, call.irqn);
    MDRV_TEST_ASSERT_TRUE(mdrv_host_hooks_op_count(MDRV_HOST_HOOK_NVIC_DISABLE_IRQ) >= 1U);
    MDRV_TEST_ASSERT_TRUE(mdrv_host_hooks_op_count(MDRV_HOST_HOOK_NVIC_CLEAR_PENDING) >= 1U);
    /* deinit must not reset or gate the shared controller bus clock. */
    MDRV_TEST_ASSERT_TRUE(tb_clock_enabled(TB_A_CI));
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_reg_shim_oob_count());
}

static void test_dma_stop_timeout_irq_cleanup(void) {
    mdrv_dma_port_state_t ps;
    mdrv_dma_config_t cfg = tb_cfg(TB_A_CI, TB_A_SLOT, TB_A_REQ, false);
    mdrv_host_hook_entry_t call;
    uint32_t irqn = tb_irqn(TB_A_CI, TB_A_SLOT);

    tb_reset();
    (void)memset(&ps, 0, sizeof(ps));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_init(&ps, &cfg));
    MDRV_TEST_ASSERT_TRUE(tb_bind_uart(TB_A_CI, TB_A_SLOT, 0U));
    MDRV_TEST_ASSERT_TRUE(tb_bind_mem(TB_A_CI, TB_A_SLOT, g_buf_a, sizeof(g_buf_a)));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                            mdrv_dma_port_start(&ps, MDRV_DMA_MEM2PERIPH, g_buf_a, 0x1000U, 4U));
    MDRV_TEST_ASSERT_TRUE(tb_inject_te(TB_A_CI, TB_A_SLOT));
    MDRV_TEST_ASSERT_TRUE((reg_read32(tb_status(TB_A_CI, TB_A_SLOT)) &
                           tb_te_mask(TB_A_CI, TB_A_SLOT)) != 0U);
    tb_set_en_delay(TB_A_CI, TB_A_SLOT, 5U);
    mdrv_test_tick_reset(0U);
    mdrv_test_tick_set_auto_step_ms(1U);
    mdrv_host_hooks_reset();
    /* EN stuck past timeout: TIMEOUT, but the NVIC line is masked and the
     * channel flags are cleared best effort while EN stays set (dma_port.h). */
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_TIMEOUT, mdrv_dma_port_stop(&ps, 2U));
    MDRV_TEST_ASSERT_TRUE((reg_read32(tb_cr(TB_A_CI, TB_A_SLOT)) & tb_en_mask()) != 0U);
    MDRV_TEST_ASSERT_TRUE(mdrv_host_hooks_last_nvic_call(&call));
    MDRV_TEST_ASSERT_EQ_U32(irqn, call.irqn);
    MDRV_TEST_ASSERT_TRUE(mdrv_host_hooks_op_count(MDRV_HOST_HOOK_NVIC_DISABLE_IRQ) >= 1U);
    MDRV_TEST_ASSERT_TRUE(mdrv_host_hooks_op_count(MDRV_HOST_HOOK_NVIC_CLEAR_PENDING) >= 1U);
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(tb_status(TB_A_CI, TB_A_SLOT)) &
                                    tb_all_flags(TB_A_CI, TB_A_SLOT));
#if defined(MDRV_FAMILY_F1) && MDRV_FAMILY_F1
    MDRV_TEST_ASSERT_EQ_U32(0U, mdrv_shadow_f1_cgif_while_active_count(TB_A_SLOT - 1U));
#endif
    /* Retry with enough time completes the delayed disable. */
    mdrv_test_tick_reset(0U);
    mdrv_test_tick_set_auto_step_ms(1U);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_stop(&ps, 10U));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(tb_cr(TB_A_CI, TB_A_SLOT)) & tb_en_mask());
    mdrv_dma_port_deinit(&ps);
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_reg_shim_oob_count());
}

#if defined(TB_WEAK_HOOK)
/* New backend hook from the dma_port.h contract: weak reference keeps this
 * test linkable against base backends that do not define it yet. */
extern void mdrv_dma_port_clock_release(uint32_t ctrl_index) __attribute__((weak));

static void test_dma_clock_release_hook(void) {
    mdrv_dma_port_state_t ps;
    mdrv_dma_config_t cfg = tb_cfg(TB_A_CI, TB_A_SLOT, TB_A_REQ, false);

    tb_reset();
    (void)memset(&ps, 0, sizeof(ps));
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_port_clock_release != NULL);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_init(&ps, &cfg));
    MDRV_TEST_ASSERT_TRUE(tb_clock_enabled(TB_A_CI));
    mdrv_dma_port_deinit(&ps);
    MDRV_TEST_ASSERT_TRUE(tb_clock_enabled(TB_A_CI));
    mdrv_dma_port_clock_release(TB_A_CI);
    MDRV_TEST_ASSERT_FALSE(tb_clock_enabled(TB_A_CI));
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_reg_shim_oob_count());
}
#endif

static void test_dma_shared_controller_isolation(void) {
    mdrv_dma_port_state_t pa;
    mdrv_dma_port_state_t pb;
    mdrv_dma_config_t ca = tb_cfg(TB_A_CI, TB_A_SLOT, TB_A_REQ, false);
    mdrv_dma_config_t cb = tb_cfg(TB_B_CI, TB_B_SLOT, TB_B_REQ, false);
    mdrv_status_t st = MDRV_OK;
    uint32_t cr_a;

    /* Deinit of slot B keeps slot A's registers and the shared clock. */
    tb_reset();
    (void)memset(&pa, 0, sizeof(pa));
    (void)memset(&pb, 0, sizeof(pb));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_init(&pa, &ca));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_init(&pb, &cb));
    MDRV_TEST_ASSERT_TRUE(tb_clock_enabled(TB_A_CI));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                            mdrv_dma_port_start(&pa, MDRV_DMA_MEM2PERIPH, g_buf_a, 0x1000U, 4U));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                            mdrv_dma_port_start(&pb, MDRV_DMA_MEM2PERIPH, g_buf_b, 0x2000U, 4U));
    cr_a = reg_read32(tb_cr(TB_A_CI, TB_A_SLOT));
    mdrv_dma_port_deinit(&pb);
    tb_expect_words_zero(&pb);
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(tb_cr(TB_B_CI, TB_B_SLOT)) & tb_en_mask());
    MDRV_TEST_ASSERT_TRUE(tb_clock_enabled(TB_A_CI));
    MDRV_TEST_ASSERT_EQ_U32(cr_a, reg_read32(tb_cr(TB_A_CI, TB_A_SLOT)));
    MDRV_TEST_ASSERT_TRUE((reg_read32(tb_cr(TB_A_CI, TB_A_SLOT)) & tb_en_mask()) != 0U);

    /* TC ack on slot A and error ack on slot B touch only their own slot. */
    tb_reset();
    (void)memset(&pa, 0, sizeof(pa));
    (void)memset(&pb, 0, sizeof(pb));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_init(&pa, &ca));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_init(&pb, &cb));
    MDRV_TEST_ASSERT_TRUE(tb_bind_uart(TB_A_CI, TB_A_SLOT, 0U));
    MDRV_TEST_ASSERT_TRUE(tb_bind_mem(TB_A_CI, TB_A_SLOT, g_buf_a, sizeof(g_buf_a)));
    MDRV_TEST_ASSERT_TRUE(tb_bind_uart(TB_B_CI, TB_B_SLOT, 0U));
    MDRV_TEST_ASSERT_TRUE(tb_bind_mem(TB_B_CI, TB_B_SLOT, g_buf_b, sizeof(g_buf_b)));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                            mdrv_dma_port_start(&pa, MDRV_DMA_MEM2PERIPH, g_buf_a, 0x1000U, 4U));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                            mdrv_dma_port_start(&pb, MDRV_DMA_MEM2PERIPH, g_buf_b, 0x2000U, 4U));
    MDRV_TEST_ASSERT_TRUE(tb_step(TB_A_CI, TB_A_SLOT, 4U));
    MDRV_TEST_ASSERT_TRUE((reg_read32(tb_status(TB_A_CI, TB_A_SLOT)) &
                           tb_tc_mask(TB_A_CI, TB_A_SLOT)) != 0U);
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_port_irq_ack(&pa, &st));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, st);
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(tb_status(TB_A_CI, TB_A_SLOT)) &
                                    tb_all_flags(TB_A_CI, TB_A_SLOT));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(tb_cr(TB_A_CI, TB_A_SLOT)) & tb_en_mask());
    /* Slot B still active, no flags set on B. */
    MDRV_TEST_ASSERT_TRUE((reg_read32(tb_cr(TB_B_CI, TB_B_SLOT)) & tb_en_mask()) != 0U);
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(tb_status(TB_B_CI, TB_B_SLOT)) &
                                    tb_all_flags(TB_B_CI, TB_B_SLOT));

    MDRV_TEST_ASSERT_TRUE(tb_inject_te(TB_B_CI, TB_B_SLOT));
    MDRV_TEST_ASSERT_TRUE((reg_read32(tb_status(TB_B_CI, TB_B_SLOT)) &
                           tb_te_mask(TB_B_CI, TB_B_SLOT)) != 0U);
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_port_irq_ack(&pb, &st));
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_DMA, st);
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(tb_status(TB_B_CI, TB_B_SLOT)) &
                                    tb_all_flags(TB_B_CI, TB_B_SLOT));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(tb_cr(TB_B_CI, TB_B_SLOT)) & tb_en_mask());
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(tb_cr(TB_A_CI, TB_A_SLOT)) & tb_en_mask());
#if defined(MDRV_FAMILY_F1) && MDRV_FAMILY_F1
    /* ES096 §2.4.1: never write CGIF while the channel is active. */
    MDRV_TEST_ASSERT_EQ_U32(0U, mdrv_shadow_f1_cgif_while_active_count(TB_A_SLOT - 1U));
    MDRV_TEST_ASSERT_EQ_U32(0U, mdrv_shadow_f1_cgif_while_active_count(TB_B_SLOT - 1U));
#endif
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_reg_shim_oob_count());
}

#if defined(TB_STREAM)
static void test_dma_fcr_mode_after_start(void) {
    mdrv_dma_port_state_t ps;
    mdrv_dma_config_t cfg = tb_cfg(TB_A_CI, TB_A_SLOT, TB_A_REQ, false);
    mdrv_dma_config_t mem_cfg = tb_cfg(TB_A_CI, TB_A_SLOT, 0U, false);

    tb_reset();
    (void)memset(&ps, 0, sizeof(ps));
    /* Peripheral transfer: direct mode DMDIS=0, FTH=01 (RM0383 §9.5.10). */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_init(&ps, &cfg));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                            mdrv_dma_port_start(&ps, MDRV_DMA_MEM2PERIPH, g_buf_a, 0x1000U, 4U));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(tb_fcr(TB_A_CI, TB_A_SLOT)) & DMA_SxFCR_DMDIS_Msk);
    MDRV_TEST_ASSERT_EQ_U32(DMA_SxFCR_FTH_0,
                            reg_read32(tb_fcr(TB_A_CI, TB_A_SLOT)) & DMA_SxFCR_FTH_Msk);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_stop(&ps, 10U));
    mdrv_dma_port_deinit(&ps);

    /* MEM2MEM: FIFO mode DMDIS=1 (direct mode forbidden, RM0383 §9.3.6). */
    (void)memset(&ps, 0, sizeof(ps));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_init(&ps, &mem_cfg));
    MDRV_TEST_ASSERT_STATUS(
        MDRV_OK, mdrv_dma_port_start(&ps, MDRV_DMA_MEM2MEM, g_buf_b,
                                     (uint32_t)(uintptr_t)g_buf_a, 8U));
    MDRV_TEST_ASSERT_TRUE((reg_read32(tb_fcr(TB_A_CI, TB_A_SLOT)) & DMA_SxFCR_DMDIS_Msk) != 0U);
#if defined(TB_H7)
    MDRV_TEST_ASSERT_EQ_U32(0U, mdrv_shadow_h7_dmamux_req_id(TB_A_CI, TB_A_SLOT));
    MDRV_TEST_ASSERT_FALSE(mdrv_shadow_h7_dma_trbuff_set(TB_A_CI, TB_A_SLOT));
#endif
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_stop(&ps, 10U));
    mdrv_dma_port_deinit(&ps);
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_reg_shim_oob_count());
}
#endif

static void test_dma_route_table_programs_requests(void) {
    static const mdrv_dir_t k_dirs[2] = {MDRV_DIR_TX, MDRV_DIR_RX};
    bool found = false;

    for (uint32_t id = 1U; id <= 8U; id++) {
        for (size_t di = 0U; di < 2U; di++) {
            mdrv_dma_route_t r;
            mdrv_dma_port_state_t ps;
            mdrv_dma_config_t cfg;
            uint32_t ci;
            uint32_t slot;
            uint32_t req;

            if (!mdrv_dma_port_map_uart((mdrv_uart_id_t)id, k_dirs[di], &r)) {
                continue;
            }
            found = true;
            ci = (uint32_t)r.ctrl;
            slot = (uint32_t)r.channel;
            req = (uint32_t)r.request;
            tb_reset();
            (void)memset(&ps, 0, sizeof(ps));
            cfg = tb_cfg(ci, slot, req, false);
            MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_validate(&cfg));
            MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_init(&ps, &cfg));
            MDRV_TEST_ASSERT_STATUS(
                MDRV_OK, mdrv_dma_port_start(&ps, MDRV_DMA_MEM2PERIPH, g_buf_a, 0x1000U, 4U));
            MDRV_TEST_ASSERT_TRUE((reg_read32(tb_cr(ci, slot)) & tb_en_mask()) != 0U);
#if defined(MDRV_FAMILY_F4) && MDRV_FAMILY_F4
            MDRV_TEST_ASSERT_EQ_U32(req << DMA_SxCR_CHSEL_Pos,
                                    reg_read32(tb_cr(ci, slot)) & DMA_SxCR_CHSEL_Msk);
#elif defined(MDRV_FAMILY_H7) && MDRV_FAMILY_H7
            MDRV_TEST_ASSERT_EQ_U32(req, mdrv_shadow_h7_dmamux_req_id(ci, slot));
            MDRV_TEST_ASSERT_TRUE(mdrv_shadow_h7_dma_trbuff_set(ci, slot));
#else
            MDRV_TEST_ASSERT_EQ_U32(0U, req);
#endif
            MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_stop(&ps, 10U));
            mdrv_dma_port_deinit(&ps);
            MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_reg_shim_oob_count());
        }
    }
    MDRV_TEST_ASSERT_TRUE(found);
}

#if defined(TB_H7)
static void tb_check_trbuff(uint32_t req, bool expected) {
    mdrv_dma_port_state_t ps;
    mdrv_dma_config_t cfg = tb_cfg(0U, 0U, req, false);

    tb_reset();
    (void)memset(&ps, 0, sizeof(ps));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_init(&ps, &cfg));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                            mdrv_dma_port_start(&ps, MDRV_DMA_MEM2PERIPH, g_buf_a, 0x1000U, 4U));
    MDRV_TEST_ASSERT_EQ_U32(req, mdrv_shadow_h7_dmamux_req_id(0U, 0U));
    MDRV_TEST_ASSERT_EQ_I32((int32_t)expected, (int32_t)mdrv_shadow_h7_dma_trbuff_set(0U, 0U));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_port_stop(&ps, 10U));
    mdrv_dma_port_deinit(&ps);
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_reg_shim_oob_count());
}

static void test_dma_h7_trbuff_request_lines(void) {
    /* RM0433 Table 124 USART/UART lines (ES0392 §2.20.4) and non-UART lines. */
    static const uint8_t k_uart_req[8] = {41U, 46U, 63U, 66U, 71U, 72U, 79U, 82U};
    static const uint8_t k_other_req[11] = {0U,  1U,  40U, 47U, 62U, 67U,
                                            70U, 73U, 78U, 83U, 115U};
    for (size_t i = 0U; i < sizeof(k_uart_req); i++) {
        tb_check_trbuff((uint32_t)k_uart_req[i], true);
    }
    for (size_t i = 0U; i < sizeof(k_other_req); i++) {
        tb_check_trbuff((uint32_t)k_other_req[i], false);
    }
}
#endif

int main(void) {
    const mdrv_test_case_t cases[] = {
        {"dma_validate_no_side_effects", test_dma_validate_no_side_effects},
        {"dma_init_en_wait_bounded", test_dma_init_en_wait_bounded},
        {"dma_init_en_timeout", test_dma_init_en_timeout},
        {"dma_start_en_wait_bounded", test_dma_start_en_wait_bounded},
        {"dma_start_en_timeout", test_dma_start_en_timeout},
        {"dma_irq_disable_and_deinit_cleanup", test_dma_irq_disable_and_deinit_cleanup},
        {"dma_stop_timeout_irq_cleanup", test_dma_stop_timeout_irq_cleanup},
#if defined(TB_WEAK_HOOK)
        {"dma_clock_release_hook", test_dma_clock_release_hook},
#endif
        {"dma_shared_controller_isolation", test_dma_shared_controller_isolation},
#if defined(TB_STREAM)
        {"dma_fcr_mode_after_start", test_dma_fcr_mode_after_start},
#endif
        {"dma_route_table_programs_requests", test_dma_route_table_programs_requests},
#if defined(TB_H7)
        {"dma_h7_trbuff_request_lines", test_dma_h7_trbuff_request_lines},
#endif
    };
    return mdrv_test_run_all(cases, sizeof(cases) / sizeof(cases[0]), "driver_backend_dma");
}
