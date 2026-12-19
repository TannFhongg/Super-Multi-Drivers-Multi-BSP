#include "fake_port_common.h"
#include "mdrv_reg_shim.h"
#include "mdrv_test.h"

static uint32_t g_hook_writes = 0U;

static uint32_t fake_sr_read_hook(const volatile uint32_t *addr, uint32_t raw_val, void *ctx) {
    (void)addr;
    (void)ctx;
    /* Simulate hardware TXE bit (bit 7) always ready on status register read */
    return raw_val | 0x80U;
}

static void fake_dr_write_hook(volatile uint32_t *addr, uint32_t new_val, void *ctx) {
    (void)addr;
    (void)new_val;
    (void)ctx;
    g_hook_writes++;
}

static void test_deterministic_rng_and_tick(void) {
    mdrv_test_init(0x12345678U);
    uint32_t first = mdrv_test_rng_u32();
    uint32_t second = mdrv_test_rng_u32();
    mdrv_test_init(0x12345678U);
    MDRV_TEST_ASSERT_EQ_U32(first, mdrv_test_rng_u32());
    MDRV_TEST_ASSERT_EQ_U32(second, mdrv_test_rng_u32());

    mdrv_test_tick_reset(100U);
    MDRV_TEST_ASSERT_EQ_U32(100U, mdrv_test_tick_get_ms());
    mdrv_test_tick_advance_ms(25U);
    MDRV_TEST_ASSERT_EQ_U32(125U, mdrv_test_tick_get_ms());
    mdrv_test_tick_set_auto_step_ms(5U);
    MDRV_TEST_ASSERT_EQ_U32(125U, mdrv_test_tick_poll_ms());
    MDRV_TEST_ASSERT_EQ_U32(130U, mdrv_test_tick_poll_ms());
}

static void test_critical_section_and_callback_recorder(void) {
    mdrv_test_cb_rec_t rec;
    uint32_t user_ctx = 42U;

    MDRV_TEST_ASSERT_FALSE(mdrv_test_crit_is_active());
    mdrv_test_crit_enter();
    mdrv_test_crit_enter();
    MDRV_TEST_ASSERT_TRUE(mdrv_test_crit_is_active());
    MDRV_TEST_ASSERT_EQ_U32(2U, mdrv_test_crit_depth());
    MDRV_TEST_ASSERT_EQ_U32(2U, mdrv_test_crit_max_depth());
    mdrv_test_crit_exit();
    mdrv_test_crit_exit();
    MDRV_TEST_ASSERT_FALSE(mdrv_test_crit_is_active());

    mdrv_test_cb_reset(&rec);
    mdrv_test_isr_enter();
    mdrv_test_cb_record(&rec, 1, 0, &user_ctx);
    mdrv_test_isr_exit();

    MDRV_TEST_ASSERT_EQ_U32(1U, rec.count);
    MDRV_TEST_ASSERT_FALSE(rec.overflow);
    MDRV_TEST_ASSERT_TRUE(rec.last_in_isr);
    MDRV_TEST_ASSERT_EQ_I32(1, rec.last_event);
    MDRV_TEST_ASSERT_STATUS(0, rec.last_status);
    MDRV_TEST_ASSERT_NOT_NULL(rec.last_ctx);

    mdrv_test_cb_record(&rec, 2, -1, NULL);
    MDRV_TEST_ASSERT_EQ_U32(2U, rec.count);
    MDRV_TEST_ASSERT_TRUE(rec.overflow);
    MDRV_TEST_ASSERT_FALSE(rec.last_in_isr);
}

static void test_register_shim_and_fake_queue(void) {
    volatile uint32_t fake_regs[4] = {0U, 0U, 0U, 0U};
    mdrv_reg_log_entry_t entry;
    mdrv_fake_status_queue_t q;

    mdrv_reg_shim_reset();
    g_hook_writes = 0U;
    mdrv_reg_shim_set_hooks(fake_sr_read_hook, fake_dr_write_hook, NULL);

    mdrv_reg_shim_write32(&fake_regs[0], 0x00000001U);
    mdrv_reg_shim_rmw32(&fake_regs[1], 0x0000000FU, 0x00000005U);
    uint32_t sr = mdrv_reg_shim_read32(&fake_regs[2]);

    MDRV_TEST_ASSERT_EQ_U32(0x80U, sr);
    MDRV_TEST_ASSERT_EQ_U32(2U, g_hook_writes);
    MDRV_TEST_ASSERT_EQ_SIZE(3U, mdrv_reg_shim_log_count());
    MDRV_TEST_ASSERT_FALSE(mdrv_reg_shim_log_overflowed());

    MDRV_TEST_ASSERT_TRUE(mdrv_reg_shim_log_get(0U, &entry));
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_REG_OP_WRITE, (int32_t)entry.op);
    MDRV_TEST_ASSERT_EQ_U32(0x00000001U, entry.value);

    MDRV_TEST_ASSERT_TRUE(mdrv_reg_shim_log_get(1U, &entry));
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_REG_OP_RMW, (int32_t)entry.op);
    MDRV_TEST_ASSERT_EQ_U32(0x85U, entry.value);

    mdrv_fake_queue_reset(&q, 0);
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_queue_push(&q, -4));
    MDRV_TEST_ASSERT_TRUE(mdrv_fake_queue_push(&q, 0));
    MDRV_TEST_ASSERT_EQ_SIZE(2U, mdrv_fake_queue_remaining(&q));
    MDRV_TEST_ASSERT_EQ_I32(-4, mdrv_fake_queue_pop(&q));
    MDRV_TEST_ASSERT_EQ_I32(0, mdrv_fake_queue_pop(&q));
    MDRV_TEST_ASSERT_EQ_I32(0, mdrv_fake_queue_pop(&q));
}

int main(void) {
    const mdrv_test_case_t cases[] = {
        {"deterministic_rng_and_tick", test_deterministic_rng_and_tick},
        {"critical_section_and_callback_recorder", test_critical_section_and_callback_recorder},
        {"register_shim_and_fake_queue", test_register_shim_and_fake_queue},
    };
    return mdrv_test_run_all(cases, sizeof(cases) / sizeof(cases[0]), "support_selftest_c11");
}
