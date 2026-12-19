/* test_driver_dma_deferred.c — permanent regression tests for deferred DMA
 * terminal completion on the REAL portable core (src/dma/dma.c) and the REAL
 * register backends (src/port/<family>/dma_<family>.c) against A3's shadow
 * CMSIS bank and the BSP owner tables (boards/common/irq_bindings.c).
 *
 * Contract under test (REQ-ARCH-DRV-003 §2.6, src/core/irq_bindings.h):
 *  - when the first IRQ observes a terminal TC/TE while EN is still set, the
 *    backend returns false with the deferral marker; the portable core marks
 *    the handle deferred, keeps it busy and emits no callback and no cache
 *    release while EN reads 1;
 *  - the BSP 1 ms SysTick hook mdrv_dma_deferred_tick() is the only retry
 *    path: it delivers COMPLETE/MDRV_OK or ERROR/MDRV_ERR_DMA exactly once
 *    after EN reads 0, outside the critical section, with no mdrv_dma_wait()
 *    and no second manual mdrv_dma_irq_handler();
 *  - abort/deinit/reuse cancel the pending deferral so a stale tick never
 *    fires; stuck-EN abort/deinit returns TIMEOUT with no callback and the
 *    retry emits ABORTED exactly once;
 *  - unrelated owners on the same controller are not disturbed and the shared
 *    controller clock is released only when the last owner is deinitialised.
 *
 * Targets use only the real core + backend + BSP tables (no stub IRQ or
 * backend_test_support.c); board_dma_addr_ok()/board_tick_ms() are stubbed
 * here with the deterministic host test tick.
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "core/irq_bindings.h"
#include "dma/dma_port.h"
#include "mdrv/board.h"
#include "mdrv/dma.h"
#include "mdrv_reg_shim.h"
#include "mdrv_test.h"
#include "reg.h"

#if defined(MDRV_FAMILY_F1) && MDRV_FAMILY_F1
#include "mdrv_shadow_f1.h"
#define TB_A_CI 0U
#define TB_A_SLOT 4U /* DMA1 channel 4 */
#define TB_A_REQ 0U
#define TB_B_CI 0U
#define TB_B_SLOT 2U /* DMA1 channel 2 */
#define TB_B_REQ 0U
#elif defined(MDRV_FAMILY_F4) && MDRV_FAMILY_F4
#include "mdrv_shadow_f4.h"
#define TB_A_CI 1U /* DMA2 */
#define TB_A_SLOT 7U /* DMA2 stream 7 */
#define TB_A_REQ 4U
#define TB_B_CI 1U
#define TB_B_SLOT 0U /* DMA2 stream 0 */
#define TB_B_REQ 4U
#define TB_STREAM 1
#else
#include "mdrv_shadow_h7.h"
#define TB_A_CI 0U /* DMA1 */
#define TB_A_SLOT 0U /* DMA1 stream 0 */
#define TB_A_REQ 42U
#define TB_B_CI 0U
#define TB_B_SLOT 4U /* DMA1 stream 4 */
#define TB_B_REQ 42U
#define TB_STREAM 1
#endif

/* Board hooks required by the portable core and the register backends. */
bool board_dma_addr_ok(const void *addr, size_t len) {
    if ((addr == NULL) || (len == 0U)) {
        return false;
    }
#if defined(MDRV_FAMILY_H7) && MDRV_FAMILY_H7
    if (((uintptr_t)addr % 32U) != 0U) {
        return false;
    }
#endif
    return true;
}

uint32_t board_tick_ms(void) {
    return mdrv_test_tick_poll_ms();
}

static MDRV_DMA_BUFFER uint8_t g_buf_a[32];
static MDRV_DMA_BUFFER uint8_t g_buf_b[32];
static mdrv_dma_t g_ha;
static mdrv_dma_t g_hb;

/* Per-handle terminal callback accounting. */
#define TB_MAX_H 2U
static mdrv_dma_t *g_h[TB_MAX_H];
static uint32_t g_ci[TB_MAX_H];
static uint32_t g_slot[TB_MAX_H];
static uint32_t g_hits[TB_MAX_H];
static uint32_t g_comp[TB_MAX_H];
static uint32_t g_err[TB_MAX_H];
static uint32_t g_abort[TB_MAX_H];
static uint32_t g_early;
static uint32_t g_in_crit;
static uint32_t g_total;

#if defined(MDRV_FAMILY_F1) && MDRV_FAMILY_F1
#define TB_CTRL_BASE(ci) ((void)(ci), (uintptr_t)DMA1_BASE)
#else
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

static uint32_t tb_en_mask(void) {
#if defined(MDRV_FAMILY_F1) && MDRV_FAMILY_F1
    return (uint32_t)DMA_CCR_EN_Msk;
#else
    return (uint32_t)DMA_SxCR_EN_Msk;
#endif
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

/* Non-circular TC injection: F1 advances the shadow channel to completion;
 * F4/H7 raise the TCIF flag directly (the shadow does not clear EN for an
 * injected flag, matching a delayed hardware disable). */
static bool tb_inject_tc(uint32_t ci, uint32_t slot) {
#if defined(MDRV_FAMILY_F1) && MDRV_FAMILY_F1
    (void)ci;
    return mdrv_shadow_f1_dma_step(slot - 1U, 1U);
#elif defined(MDRV_FAMILY_F4) && MDRV_FAMILY_F4
    return mdrv_shadow_f4_dma_inject_error(ci, slot, (1U << 5U));
#else
    return mdrv_shadow_h7_dma_inject_error(ci, slot, (1U << 5U));
#endif
}

static void tb_cb(mdrv_dma_t *d, mdrv_xfer_event_t ev, mdrv_status_t st, void *ctx) {
    (void)ctx;
    g_total++;
    if (mdrv_test_crit_is_active()) {
        g_in_crit++;
    }
    for (uint32_t i = 0U; i < TB_MAX_H; i++) {
        if (g_h[i] == d) {
            g_hits[i]++;
            if ((ev == MDRV_EVENT_COMPLETE) && (st == MDRV_OK)) {
                g_comp[i]++;
            } else if ((ev == MDRV_EVENT_ERROR) && (st == MDRV_ERR_DMA)) {
                g_err[i]++;
            } else if ((ev == MDRV_EVENT_ABORTED) && (st == MDRV_ERR_ABORTED)) {
                g_abort[i]++;
            }
            if ((ev != MDRV_EVENT_ABORTED) &&
                ((reg_read32(tb_cr(g_ci[i], g_slot[i])) & tb_en_mask()) != 0U)) {
                g_early++;
            }
        }
    }
}

static void tb_setup(void) {
    mdrv_reg_shim_reset();
    mdrv_test_tick_reset(0U);
    mdrv_test_crit_reset();
    (void)memset(mdrv_dma_owners, 0, sizeof(mdrv_dma_owners));
    (void)memset(mdrv_uart_owners, 0, sizeof(mdrv_uart_owners));
    (void)memset(&g_ha, 0, sizeof(g_ha));
    (void)memset(&g_hb, 0, sizeof(g_hb));
    for (uint32_t i = 0U; i < TB_MAX_H; i++) {
        g_h[i] = NULL;
        g_ci[i] = 0U;
        g_slot[i] = 0U;
        g_hits[i] = 0U;
        g_comp[i] = 0U;
        g_err[i] = 0U;
        g_abort[i] = 0U;
    }
    g_early = 0U;
    g_in_crit = 0U;
    g_total = 0U;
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

static mdrv_dma_config_t tb_cfg(uint32_t ci, uint32_t slot, uint32_t req, mdrv_dma_t *h) {
    mdrv_dma_config_t cfg = MDRV_DMA_CONFIG_DEFAULT;
    cfg.ctrl = (mdrv_dma_ctrl_t)ci;
    cfg.channel = (uint8_t)slot;
    cfg.request = (uint8_t)req;
    cfg.width = MDRV_DMA_WIDTH_8;
    cfg.priority = MDRV_DMA_PRIO_MEDIUM;
    cfg.circular = false;
    cfg.cb = tb_cb;
    cfg.cb_ctx = h;
    return cfg;
}

static void tb_register_handle(uint32_t idx, mdrv_dma_t *h, uint32_t ci, uint32_t slot) {
    g_h[idx] = h;
    g_ci[idx] = ci;
    g_slot[idx] = slot;
}

static bool tb_start_one(mdrv_dma_t *h, uint32_t ci, uint32_t slot, uint32_t req,
                         uint8_t *buf) {
    mdrv_dma_config_t cfg = tb_cfg(ci, slot, req, h);
    if (mdrv_dma_init(h, &cfg) != MDRV_OK) {
        return false;
    }
    if (!tb_bind_uart(ci, slot, 0U) || !tb_bind_mem(ci, slot, buf, 32U)) {
        return false;
    }
    return mdrv_dma_start(h, MDRV_DMA_MEM2PERIPH, buf, 0x100U, 1U) == MDRV_OK;
}

/* Simulated SysTick: each iteration advances 1 ms and calls the real deferred
 * tick hook exactly as the BSP SysTick handler does. No other retry path. */
static void tb_run_ticks(uint32_t ticks) {
    for (uint32_t i = 0U; i < ticks; i++) {
        mdrv_test_tick_advance_ms(1U);
        mdrv_dma_deferred_tick();
    }
}

/* Drive the shadow EN-clear countdown by register reads until EN reads 0. */
static bool tb_poll_en_clear(uint32_t ci, uint32_t slot, uint32_t max_polls) {
    for (uint32_t i = 0U; i < max_polls; i++) {
        if ((reg_read32(tb_cr(ci, slot)) & tb_en_mask()) == 0U) {
            return true;
        }
    }
    return (reg_read32(tb_cr(ci, slot)) & tb_en_mask()) == 0U;
}

/* Ticks until the deferred event is delivered (or the budget runs out). */
static bool tb_tick_until_done(uint32_t slot_idx, uint32_t max_ticks) {
    for (uint32_t i = 0U; i < max_ticks; i++) {
        if (g_hits[slot_idx] != 0U) {
            return true;
        }
        mdrv_test_tick_advance_ms(1U);
        mdrv_dma_deferred_tick();
    }
    return g_hits[slot_idx] != 0U;
}

static void test_deferred_async_te_no_early_exactly_once(void) {
    mdrv_dma_t *h = &g_ha;

    tb_setup();
    tb_register_handle(0U, h, TB_A_CI, TB_A_SLOT);
    MDRV_TEST_ASSERT_TRUE(tb_start_one(h, TB_A_CI, TB_A_SLOT, TB_A_REQ, g_buf_a));

    tb_set_en_delay(TB_A_CI, TB_A_SLOT, 50U);
    MDRV_TEST_ASSERT_TRUE(tb_inject_te(TB_A_CI, TB_A_SLOT));
    mdrv_dma_irq_handler((mdrv_dma_ctrl_t)TB_A_CI, (uint8_t)TB_A_SLOT);
    /* EN has not cleared: no callback, no buffer release, still busy. */
    MDRV_TEST_ASSERT_TRUE((reg_read32(tb_cr(TB_A_CI, TB_A_SLOT)) & tb_en_mask()) != 0U);
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_is_busy(h));
    MDRV_TEST_ASSERT_EQ_U32(0U, g_total);

    /* Ticks while EN is still set must stay silent. */
    for (uint32_t i = 0U; i < 5U; i++) {
        mdrv_test_tick_advance_ms(1U);
        mdrv_dma_deferred_tick();
        if ((reg_read32(tb_cr(TB_A_CI, TB_A_SLOT)) & tb_en_mask()) != 0U) {
            MDRV_TEST_ASSERT_EQ_U32(0U, g_total);
        }
    }
    MDRV_TEST_ASSERT_TRUE(tb_tick_until_done(0U, 120U));
    MDRV_TEST_ASSERT_EQ_U32(0U, reg_read32(tb_cr(TB_A_CI, TB_A_SLOT)) & tb_en_mask());
    MDRV_TEST_ASSERT_EQ_U32(1U, g_hits[0]);
    MDRV_TEST_ASSERT_EQ_U32(1U, g_err[0]);
    MDRV_TEST_ASSERT_EQ_U32(0U, g_comp[0]);
    MDRV_TEST_ASSERT_EQ_U32(0U, g_early);
    MDRV_TEST_ASSERT_EQ_U32(0U, g_in_crit);
    MDRV_TEST_ASSERT_FALSE(mdrv_dma_is_busy(h));

    /* Further ticks never duplicate the terminal event. */
    tb_run_ticks(10U);
    MDRV_TEST_ASSERT_EQ_U32(1U, g_total);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(h));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_total);
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_reg_shim_oob_count());
}

static void test_deferred_async_tc_complete_once(void) {
    mdrv_dma_t *h = &g_ha;

    tb_setup();
    tb_register_handle(0U, h, TB_A_CI, TB_A_SLOT);
    MDRV_TEST_ASSERT_TRUE(tb_start_one(h, TB_A_CI, TB_A_SLOT, TB_A_REQ, g_buf_a));
    tb_set_en_delay(TB_A_CI, TB_A_SLOT, 50U);
    MDRV_TEST_ASSERT_TRUE(tb_inject_tc(TB_A_CI, TB_A_SLOT));
    mdrv_dma_irq_handler((mdrv_dma_ctrl_t)TB_A_CI, (uint8_t)TB_A_SLOT);
    MDRV_TEST_ASSERT_TRUE((reg_read32(tb_cr(TB_A_CI, TB_A_SLOT)) & tb_en_mask()) != 0U);
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_is_busy(h));
    MDRV_TEST_ASSERT_EQ_U32(0U, g_total);

    /* No mdrv_dma_wait() and no second manual IRQ: ticks alone deliver. */
    MDRV_TEST_ASSERT_TRUE(tb_tick_until_done(0U, 120U));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_hits[0]);
    MDRV_TEST_ASSERT_EQ_U32(1U, g_comp[0]);
    MDRV_TEST_ASSERT_EQ_U32(0U, g_err[0]);
    MDRV_TEST_ASSERT_EQ_U32(0U, g_early);
    MDRV_TEST_ASSERT_EQ_U32(0U, g_in_crit);
    MDRV_TEST_ASSERT_FALSE(mdrv_dma_is_busy(h));
    tb_run_ticks(10U);
    MDRV_TEST_ASSERT_EQ_U32(1U, g_total);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(h));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_total);
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_reg_shim_oob_count());
}

static void test_deferred_abort_after_en_clear_cancels(void) {
    mdrv_dma_t *h = &g_ha;

    tb_setup();
    tb_register_handle(0U, h, TB_A_CI, TB_A_SLOT);
    MDRV_TEST_ASSERT_TRUE(tb_start_one(h, TB_A_CI, TB_A_SLOT, TB_A_REQ, g_buf_a));
    tb_set_en_delay(TB_A_CI, TB_A_SLOT, 50U);
    MDRV_TEST_ASSERT_TRUE(tb_inject_te(TB_A_CI, TB_A_SLOT));
    mdrv_dma_irq_handler((mdrv_dma_ctrl_t)TB_A_CI, (uint8_t)TB_A_SLOT);
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_is_busy(h));
    MDRV_TEST_ASSERT_EQ_U32(0U, g_total);

    /* EN clears before any tick: the deferred event must not fire yet. */
    MDRV_TEST_ASSERT_TRUE(tb_poll_en_clear(TB_A_CI, TB_A_SLOT, 200U));
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_is_busy(h));
    MDRV_TEST_ASSERT_EQ_U32(0U, g_total);

    /* Abort cancels the deferred marker and emits ABORTED once. */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_abort(h));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_total);
    MDRV_TEST_ASSERT_EQ_U32(1U, g_abort[0]);
    MDRV_TEST_ASSERT_EQ_U32(0U, g_err[0]);
    MDRV_TEST_ASSERT_FALSE(mdrv_dma_is_busy(h));
    /* Stale ticks after abort/deinit never deliver the old ERROR. */
    tb_run_ticks(10U);
    MDRV_TEST_ASSERT_EQ_U32(1U, g_total);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(h));
    tb_run_ticks(5U);
    MDRV_TEST_ASSERT_EQ_U32(1U, g_total);
    MDRV_TEST_ASSERT_EQ_U32(0U, g_err[0]);
    MDRV_TEST_ASSERT_EQ_U32(0U, g_early);
    MDRV_TEST_ASSERT_EQ_U32(0U, g_in_crit);
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_reg_shim_oob_count());
}

static void test_deferred_abort_stuck_then_retry(void) {
    mdrv_dma_t *h = &g_ha;

    tb_setup();
    tb_register_handle(0U, h, TB_A_CI, TB_A_SLOT);
    MDRV_TEST_ASSERT_TRUE(tb_start_one(h, TB_A_CI, TB_A_SLOT, TB_A_REQ, g_buf_a));
    tb_set_en_delay(TB_A_CI, TB_A_SLOT, 500U);
    MDRV_TEST_ASSERT_TRUE(tb_inject_te(TB_A_CI, TB_A_SLOT));
    mdrv_dma_irq_handler((mdrv_dma_ctrl_t)TB_A_CI, (uint8_t)TB_A_SLOT);
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_is_busy(h));
    tb_run_ticks(3U);
    MDRV_TEST_ASSERT_EQ_U32(0U, g_total);
    MDRV_TEST_ASSERT_TRUE((reg_read32(tb_cr(TB_A_CI, TB_A_SLOT)) & tb_en_mask()) != 0U);

    /* Stuck EN: abort returns TIMEOUT, no ABORTED, claim/busy retained. */
    mdrv_test_tick_reset(0U);
    mdrv_test_tick_set_auto_step_ms(1U);
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_TIMEOUT, mdrv_dma_abort(h));
    MDRV_TEST_ASSERT_EQ_U32(0U, g_total);
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_is_busy(h));
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_owners[TB_A_CI][TB_A_SLOT] == h);

    /* EN clears later: ticks must NOT deliver the cancelled deferred ERROR. */
    mdrv_test_tick_set_auto_step_ms(0U);
    MDRV_TEST_ASSERT_TRUE(tb_poll_en_clear(TB_A_CI, TB_A_SLOT, 1200U));
    tb_run_ticks(10U);
    MDRV_TEST_ASSERT_EQ_U32(0U, g_total);
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_is_busy(h));

    /* Bounded abort retry observes EN=0 -> ABORTED exactly once. */
    mdrv_test_tick_set_auto_step_ms(1U);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_abort(h));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_total);
    MDRV_TEST_ASSERT_EQ_U32(1U, g_abort[0]);
    MDRV_TEST_ASSERT_EQ_U32(0U, g_err[0]);
    MDRV_TEST_ASSERT_FALSE(mdrv_dma_is_busy(h));
    tb_run_ticks(5U);
    MDRV_TEST_ASSERT_EQ_U32(1U, g_total);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(h));
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_reg_shim_oob_count());
}

static void test_deferred_deinit_cancels(void) {
    mdrv_dma_t *h = &g_ha;

    /* Successful deinit retry after EN cleared: ABORTED once, no ERROR. */
    tb_setup();
    tb_register_handle(0U, h, TB_A_CI, TB_A_SLOT);
    MDRV_TEST_ASSERT_TRUE(tb_start_one(h, TB_A_CI, TB_A_SLOT, TB_A_REQ, g_buf_a));
    tb_set_en_delay(TB_A_CI, TB_A_SLOT, 50U);
    MDRV_TEST_ASSERT_TRUE(tb_inject_te(TB_A_CI, TB_A_SLOT));
    mdrv_dma_irq_handler((mdrv_dma_ctrl_t)TB_A_CI, (uint8_t)TB_A_SLOT);
    MDRV_TEST_ASSERT_TRUE(tb_poll_en_clear(TB_A_CI, TB_A_SLOT, 200U));
    MDRV_TEST_ASSERT_EQ_U32(0U, g_total);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(h));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_total);
    MDRV_TEST_ASSERT_EQ_U32(1U, g_abort[0]);
    MDRV_TEST_ASSERT_EQ_U32(0U, g_err[0]);
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_owners[TB_A_CI][TB_A_SLOT] == NULL);
    tb_run_ticks(10U);
    MDRV_TEST_ASSERT_EQ_U32(1U, g_total);

    /* Stuck deinit: TIMEOUT keeps owner/clock; ticks never fire once EN=0. */
    tb_setup();
    tb_register_handle(0U, h, TB_A_CI, TB_A_SLOT);
    MDRV_TEST_ASSERT_TRUE(tb_start_one(h, TB_A_CI, TB_A_SLOT, TB_A_REQ, g_buf_a));
    tb_set_en_delay(TB_A_CI, TB_A_SLOT, 500U);
    MDRV_TEST_ASSERT_TRUE(tb_inject_te(TB_A_CI, TB_A_SLOT));
    mdrv_dma_irq_handler((mdrv_dma_ctrl_t)TB_A_CI, (uint8_t)TB_A_SLOT);
    mdrv_test_tick_reset(0U);
    mdrv_test_tick_set_auto_step_ms(1U);
    MDRV_TEST_ASSERT_STATUS(MDRV_ERR_TIMEOUT, mdrv_dma_deinit(h));
    MDRV_TEST_ASSERT_EQ_U32(0U, g_total);
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_is_busy(h));
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_owners[TB_A_CI][TB_A_SLOT] == h);
    MDRV_TEST_ASSERT_TRUE(tb_clock_enabled(TB_A_CI));
    mdrv_test_tick_set_auto_step_ms(0U);
    MDRV_TEST_ASSERT_TRUE(tb_poll_en_clear(TB_A_CI, TB_A_SLOT, 1200U));
    tb_run_ticks(10U);
    MDRV_TEST_ASSERT_EQ_U32(0U, g_total);
    mdrv_test_tick_set_auto_step_ms(1U);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(h));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_total);
    MDRV_TEST_ASSERT_EQ_U32(1U, g_abort[0]);
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_owners[TB_A_CI][TB_A_SLOT] == NULL);
    tb_run_ticks(5U);
    MDRV_TEST_ASSERT_EQ_U32(1U, g_total);
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_reg_shim_oob_count());
}

static void test_deferred_reuse_no_stale(void) {
    mdrv_dma_t *h = &g_ha;

    tb_setup();
    tb_register_handle(0U, h, TB_A_CI, TB_A_SLOT);
    MDRV_TEST_ASSERT_TRUE(tb_start_one(h, TB_A_CI, TB_A_SLOT, TB_A_REQ, g_buf_a));
    tb_set_en_delay(TB_A_CI, TB_A_SLOT, 50U);
    MDRV_TEST_ASSERT_TRUE(tb_inject_te(TB_A_CI, TB_A_SLOT));
    mdrv_dma_irq_handler((mdrv_dma_ctrl_t)TB_A_CI, (uint8_t)TB_A_SLOT);
    MDRV_TEST_ASSERT_TRUE(tb_poll_en_clear(TB_A_CI, TB_A_SLOT, 200U));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_abort(h));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_abort[0]);

    /* Reuse the same handle for a new transfer: the old deferral is gone. */
    tb_set_en_delay(TB_A_CI, TB_A_SLOT, 0U);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                            mdrv_dma_start(h, MDRV_DMA_MEM2PERIPH, g_buf_a, 0x200U, 1U));
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_is_busy(h));
    tb_run_ticks(5U);
    MDRV_TEST_ASSERT_EQ_U32(1U, g_total); /* only the old ABORTED */
    MDRV_TEST_ASSERT_EQ_U32(0U, g_err[0]);

    /* New transfer completes normally once (non-delayed TC). */
    MDRV_TEST_ASSERT_TRUE(tb_inject_tc(TB_A_CI, TB_A_SLOT));
    mdrv_dma_irq_handler((mdrv_dma_ctrl_t)TB_A_CI, (uint8_t)TB_A_SLOT);
    MDRV_TEST_ASSERT_EQ_U32(2U, g_total);
    MDRV_TEST_ASSERT_EQ_U32(1U, g_comp[0]);
    MDRV_TEST_ASSERT_EQ_U32(0U, g_err[0]);
    MDRV_TEST_ASSERT_EQ_U32(0U, g_early);
    MDRV_TEST_ASSERT_FALSE(mdrv_dma_is_busy(h));
    tb_run_ticks(5U);
    MDRV_TEST_ASSERT_EQ_U32(2U, g_total);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(h));
    MDRV_TEST_ASSERT_EQ_U32(2U, g_total);
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_reg_shim_oob_count());
}

static void test_deferred_unrelated_owner(void) {
    mdrv_dma_t *ha = &g_ha;
    mdrv_dma_t *hb = &g_hb;

    tb_setup();
    tb_register_handle(0U, ha, TB_A_CI, TB_A_SLOT);
    tb_register_handle(1U, hb, TB_B_CI, TB_B_SLOT);
    MDRV_TEST_ASSERT_TRUE(tb_start_one(ha, TB_A_CI, TB_A_SLOT, TB_A_REQ, g_buf_a));
    MDRV_TEST_ASSERT_TRUE(tb_start_one(hb, TB_B_CI, TB_B_SLOT, TB_B_REQ, g_buf_b));

    /* Defer A while B runs normally on the same controller. */
    tb_set_en_delay(TB_A_CI, TB_A_SLOT, 50U);
    MDRV_TEST_ASSERT_TRUE(tb_inject_te(TB_A_CI, TB_A_SLOT));
    mdrv_dma_irq_handler((mdrv_dma_ctrl_t)TB_A_CI, (uint8_t)TB_A_SLOT);
    MDRV_TEST_ASSERT_EQ_U32(0U, g_total);
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_is_busy(ha));
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_is_busy(hb));

    /* B completes immediately and independently. */
    MDRV_TEST_ASSERT_TRUE(tb_inject_te(TB_B_CI, TB_B_SLOT));
    mdrv_dma_irq_handler((mdrv_dma_ctrl_t)TB_B_CI, (uint8_t)TB_B_SLOT);
    MDRV_TEST_ASSERT_EQ_U32(1U, g_hits[1]);
    MDRV_TEST_ASSERT_EQ_U32(1U, g_err[1]);
    MDRV_TEST_ASSERT_EQ_U32(0U, g_hits[0]);
    MDRV_TEST_ASSERT_FALSE(mdrv_dma_is_busy(hb));
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_is_busy(ha));

    /* Ticks deliver only A, and A stays pending until its own EN clears. */
    MDRV_TEST_ASSERT_TRUE(tb_tick_until_done(0U, 120U));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_hits[0]);
    MDRV_TEST_ASSERT_EQ_U32(1U, g_err[0]);
    MDRV_TEST_ASSERT_EQ_U32(1U, g_hits[1]);
    MDRV_TEST_ASSERT_EQ_U32(2U, g_total);
    MDRV_TEST_ASSERT_EQ_U32(0U, g_early);
    MDRV_TEST_ASSERT_EQ_U32(0U, g_in_crit);

    /* Deinit of A keeps B's owner slot and the shared clock enabled. */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(ha));
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_owners[TB_A_CI][TB_A_SLOT] == NULL);
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_owners[TB_B_CI][TB_B_SLOT] == hb);
    MDRV_TEST_ASSERT_TRUE(tb_clock_enabled(TB_B_CI));
    tb_run_ticks(5U);
    MDRV_TEST_ASSERT_EQ_U32(2U, g_total);
    MDRV_TEST_ASSERT_TRUE(tb_clock_enabled(TB_B_CI));

    /* Releasing the last owner gates the shared controller clock. */
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(hb));
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_owners[TB_B_CI][TB_B_SLOT] == NULL);
    MDRV_TEST_ASSERT_FALSE(tb_clock_enabled(TB_B_CI));
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_reg_shim_oob_count());
}

static void test_deferred_tick_noop_and_spurious(void) {
    mdrv_dma_t *h = &g_ha;
    size_t log_before;

    tb_setup();
    /* No owner at all: ticks are a no-op and touch no register. */
    log_before = mdrv_reg_shim_log_count();
    tb_run_ticks(5U);
    MDRV_TEST_ASSERT_EQ_SIZE(log_before, mdrv_reg_shim_log_count());
    MDRV_TEST_ASSERT_EQ_U32(0U, g_total);

    /* Initialised but unmarked handle: tick must not scan its hardware. */
    tb_register_handle(0U, h, TB_A_CI, TB_A_SLOT);
    {
        mdrv_dma_config_t cfg = tb_cfg(TB_A_CI, TB_A_SLOT, TB_A_REQ, h);
        MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_init(h, &cfg));
    }
    log_before = mdrv_reg_shim_log_count();
    tb_run_ticks(5U);
    MDRV_TEST_ASSERT_EQ_SIZE(log_before, mdrv_reg_shim_log_count());
    MDRV_TEST_ASSERT_EQ_U32(0U, g_total);

    /* Active transfer with no terminal flag: spurious IRQ does not arm the
     * deferred marker, so ticks stay silent and the handle stays busy. */
    MDRV_TEST_ASSERT_TRUE(tb_bind_uart(TB_A_CI, TB_A_SLOT, 0U));
    MDRV_TEST_ASSERT_TRUE(tb_bind_mem(TB_A_CI, TB_A_SLOT, g_buf_a, 32U));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK,
                            mdrv_dma_start(h, MDRV_DMA_MEM2PERIPH, g_buf_a, 0x100U, 1U));
    mdrv_dma_irq_handler((mdrv_dma_ctrl_t)TB_A_CI, (uint8_t)TB_A_SLOT);
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_is_busy(h));
    tb_run_ticks(5U);
    MDRV_TEST_ASSERT_EQ_U32(0U, g_total);
    MDRV_TEST_ASSERT_TRUE(mdrv_dma_is_busy(h));
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_abort(h));
    MDRV_TEST_ASSERT_EQ_U32(1U, g_total);
    MDRV_TEST_ASSERT_EQ_U32(1U, g_abort[0]);
    MDRV_TEST_ASSERT_STATUS(MDRV_OK, mdrv_dma_deinit(h));
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_reg_shim_oob_count());
}

int main(void) {
    const mdrv_test_case_t cases[] = {
        {"deferred_async_te_no_early_exactly_once", test_deferred_async_te_no_early_exactly_once},
        {"deferred_async_tc_complete_once", test_deferred_async_tc_complete_once},
        {"deferred_abort_after_en_clear_cancels", test_deferred_abort_after_en_clear_cancels},
        {"deferred_abort_stuck_then_retry", test_deferred_abort_stuck_then_retry},
        {"deferred_deinit_cancels", test_deferred_deinit_cancels},
        {"deferred_reuse_no_stale", test_deferred_reuse_no_stale},
        {"deferred_unrelated_owner", test_deferred_unrelated_owner},
        {"deferred_tick_noop_and_spurious", test_deferred_tick_noop_and_spurious},
    };
    return mdrv_test_run_all(cases, sizeof(cases) / sizeof(cases[0]), "dma_deferred");
}
