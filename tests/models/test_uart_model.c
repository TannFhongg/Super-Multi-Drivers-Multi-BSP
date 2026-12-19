#include "mdrv_test.h"
#include "mdrv_uart_model.h"
#include "vectors/uart_baud_vectors.h"

static void model_cb_shim(mdrv_model_event_t evt, uint8_t err_flags, void *ctx) {
    mdrv_test_cb_rec_t *rec = (mdrv_test_cb_rec_t *)ctx;
    mdrv_test_cb_record(rec, (int32_t)evt, (int32_t)err_flags, ctx);
}

static void test_uart_golden_baud_vectors(void) {
    for (size_t i = 0U; i < k_mdrv_uart_baud_vector_count; i++) {
        const mdrv_uart_baud_vec_t *v = &k_mdrv_uart_baud_vectors[i];
        mdrv_uart_baud_result_t res;
        bool ok = mdrv_uart_model_compute_brr((mdrv_model_family_t)v->family, v->f_ck_hz, v->baud,
                                              v->over8, &res);

        MDRV_TEST_ASSERT_EQ_U32((uint32_t)v->expected_valid, (uint32_t)ok);
        MDRV_TEST_ASSERT_EQ_U32((uint32_t)v->expected_valid, (uint32_t)res.valid);
        if (v->expected_valid) {
            MDRV_TEST_ASSERT_EQ_U32((uint32_t)v->expected_presc_code, (uint32_t)res.presc_code);
            MDRV_TEST_ASSERT_EQ_U32((uint32_t)v->expected_presc_div, (uint32_t)res.presc_div);
            MDRV_TEST_ASSERT_EQ_U32(v->expected_divisor_d, res.divisor_d);
            MDRV_TEST_ASSERT_EQ_U32((uint32_t)v->expected_brr, (uint32_t)res.brr);
            MDRV_TEST_ASSERT_EQ_U32(v->expected_actual_baud_floor, res.actual_baud_floor);
            MDRV_TEST_ASSERT_EQ_U32(v->expected_err_permille_floor, res.err_permille_floor);
        }
    }
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_model_compute_brr(MDRV_MODEL_FAM_F1, 72000000U, 115200U, false, NULL));
}

static void test_dma_golden_conflict_vectors(void) {
    for (size_t i = 0U; i < k_mdrv_dma_conflict_vector_count; i++) {
        const mdrv_dma_conflict_vec_t *v = &k_mdrv_dma_conflict_vectors[i];
        bool conflict = mdrv_dma_model_conflicts((mdrv_model_family_t)v->family, v->ctrl_a,
                                                 v->stream_or_ch_a, v->ctrl_b, v->stream_or_ch_b);
        MDRV_TEST_ASSERT_EQ_U32((uint32_t)v->expected_conflict, (uint32_t)conflict);
    }
}

static void test_uart_model_wrap_overrun_and_ovrdis(void) {
    uint8_t buf[4] = {0U};
    uint8_t err[4] = {0U};
    uint8_t byte = 0U;
    uint8_t ef = 0U;
    mdrv_uart_model_t m;

    MDRV_TEST_ASSERT_FALSE(mdrv_uart_model_init(NULL, buf, err, 4U, false));
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_model_init(&m, NULL, err, 4U, false));
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_model_init(&m, buf, err, 4U, false));

    for (uint8_t i = 0U; i < 4U; i++) {
        MDRV_TEST_ASSERT_TRUE(mdrv_uart_model_rx_inject(&m, (uint8_t)(0x30U + i), 0U));
    }
    /* Full ring triggers ORE when ovrdis=false */
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_model_rx_inject(&m, 0xFFU, 0U));
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_model_take_ore(&m));
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_model_take_ore(&m));
    MDRV_TEST_ASSERT_EQ_U32(1U, m.error_count);

    /* Drain 2 bytes, wrap 2 more with FE on the second byte */
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_model_rx_pop(&m, &byte, &ef));
    MDRV_TEST_ASSERT_EQ_U32(0x30U, (uint32_t)byte);
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_model_rx_pop(&m, &byte, &ef));
    MDRV_TEST_ASSERT_EQ_U32(0x31U, (uint32_t)byte);
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_model_rx_inject(&m, 0x55U, MDRV_MODEL_UART_ERR_NONE));
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_model_rx_inject(&m, 0x66U, MDRV_MODEL_UART_ERR_FE));
    MDRV_TEST_ASSERT_EQ_U32(2U, m.error_count);

    for (uint32_t k = 0U; k < 3U; k++) {
        MDRV_TEST_ASSERT_TRUE(mdrv_uart_model_rx_pop(&m, &byte, &ef));
    }
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_model_rx_pop(&m, &byte, &ef));
    MDRV_TEST_ASSERT_EQ_U32(0x66U, (uint32_t)byte);
    MDRV_TEST_ASSERT_EQ_U32(MDRV_MODEL_UART_ERR_FE, (uint32_t)ef);
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_model_rx_pop(&m, &byte, &ef));

    /* OVRDIS suppresses ORE flag and error callback */
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_model_init(&m, buf, err, 2U, true));
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_model_rx_inject(&m, 1U, 0U));
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_model_rx_inject(&m, 2U, 0U));
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_model_rx_inject(&m, 3U, 0U));
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_model_take_ore(&m));
    MDRV_TEST_ASSERT_EQ_U32(0U, m.error_count);
}

static void test_uart_model_peer_abort_and_callback_once(void) {
    static const uint8_t frame[5] = {'h', 'e', 'l', 'l', 'o'};
    static uint8_t rx_a[8];
    static uint8_t er_a[8];
    static uint8_t rx_b[8];
    static uint8_t er_b[8];
    static mdrv_uart_model_t a;
    static mdrv_uart_model_t b;
    uint8_t got[5] = {0U};
    uint8_t err_out = 0U;
    mdrv_test_cb_rec_t rec;

    mdrv_test_cb_reset(&rec);
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_model_init(&a, rx_a, er_a, sizeof(rx_a), false));
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_model_init(&b, rx_b, er_b, sizeof(rx_b), false));
    mdrv_uart_model_set_callback(&a, model_cb_shim, &rec);
    mdrv_uart_model_connect_peer(&a, &b);

    /* Zero-length transfer succeeds with no callback */
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_model_tx_start(&a, frame, 0U));
    MDRV_TEST_ASSERT_EQ_U32(0U, rec.count);

    /* Multi-step TX -> peer RX emits COMPLETE exactly once */
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_model_tx_start(&a, frame, sizeof(frame)));
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_model_tx_start(&a, frame, sizeof(frame)));
    MDRV_TEST_ASSERT_EQ_SIZE(2U, mdrv_uart_model_tx_step(&a, 2U, MDRV_MODEL_UART_ERR_NONE));
    MDRV_TEST_ASSERT_EQ_U32(0U, rec.count);
    MDRV_TEST_ASSERT_EQ_SIZE(3U, mdrv_uart_model_tx_step(&a, 4U, MDRV_MODEL_UART_ERR_NONE));
    MDRV_TEST_ASSERT_EQ_U32(1U, rec.count);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_MODEL_EVT_COMPLETE, rec.last_event);
    for (size_t i = 0U; i < sizeof(got); i++) {
        MDRV_TEST_ASSERT_TRUE(mdrv_uart_model_rx_pop(&b, &got[i], &err_out));
    }
    MDRV_TEST_ASSERT_MEM_EQ(frame, got, sizeof(frame));

    /* Mid-transfer abort emits ABORTED once; second abort is a no-op */
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_model_tx_start(&a, frame, sizeof(frame)));
    MDRV_TEST_ASSERT_EQ_SIZE(1U, mdrv_uart_model_tx_step(&a, 1U, MDRV_MODEL_UART_ERR_NONE));
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_model_tx_abort(&a));
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_model_tx_abort(&a));
    MDRV_TEST_ASSERT_EQ_U32(1U, a.aborted_count);
    MDRV_TEST_ASSERT_EQ_U32(2U, rec.count);

    /* Error injection terminates active TX with ERROR once */
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_model_tx_start(&a, frame, sizeof(frame)));
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_uart_model_tx_step(&a, 2U, MDRV_MODEL_UART_ERR_NE));
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_MODEL_EVT_ERROR, rec.last_event);
    MDRV_TEST_ASSERT_EQ_I32((int32_t)MDRV_MODEL_UART_ERR_NE, rec.last_status);
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_model_tx_abort(&a));

    mdrv_uart_model_inject_idle(&b);
    MDRV_TEST_ASSERT_TRUE(mdrv_uart_model_take_idle(&b));
    MDRV_TEST_ASSERT_FALSE(mdrv_uart_model_take_idle(&b));
}

int main(void) {
    const mdrv_test_case_t cases[] = {
        {"uart_golden_baud_vectors", test_uart_golden_baud_vectors},
        {"dma_golden_conflict_vectors", test_dma_golden_conflict_vectors},
        {"uart_model_wrap_overrun_and_ovrdis", test_uart_model_wrap_overrun_and_ovrdis},
        {"uart_model_peer_abort_and_callback_once", test_uart_model_peer_abort_and_callback_once},
    };
    return mdrv_test_run_all(cases, sizeof(cases) / sizeof(cases[0]), "uart_model_c11");
}
