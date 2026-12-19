#include "core/ringbuf.h"
#include "mdrv_test.h"

static void test_ringbuf_init_and_null_safety(void) {
    uint8_t storage[8] = {0U};
    uint8_t dst[4] = {0U};
    uint8_t byte_out = 0U;
    mdrv_ringbuf_t rb;

    MDRV_TEST_ASSERT_FALSE(mdrv_ringbuf_init(NULL, storage, sizeof(storage)));
    MDRV_TEST_ASSERT_FALSE(mdrv_ringbuf_init(&rb, NULL, sizeof(storage)));

    /* NULL buffer with size == 0 creates a valid disabled ring buffer */
    MDRV_TEST_ASSERT_TRUE(mdrv_ringbuf_init(&rb, NULL, 0U));
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_ringbuf_count(&rb));
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_ringbuf_space(&rb));
    MDRV_TEST_ASSERT_TRUE(mdrv_ringbuf_is_empty(&rb));
    MDRV_TEST_ASSERT_TRUE(mdrv_ringbuf_is_full(&rb));
    MDRV_TEST_ASSERT_FALSE(mdrv_ringbuf_push(&rb, 0xAAU));
    MDRV_TEST_ASSERT_FALSE(mdrv_ringbuf_pop(&rb, &byte_out));
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_ringbuf_read(&rb, dst, sizeof(dst)));

    /* Non-NULL buffer with size == 0 must still reject push */
    MDRV_TEST_ASSERT_TRUE(mdrv_ringbuf_init(&rb, storage, 0U));
    MDRV_TEST_ASSERT_FALSE(mdrv_ringbuf_push(&rb, 0xBBU));

    /* NULL rb/dst parameter defensive behavior */
    mdrv_ringbuf_reset(NULL);
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_ringbuf_count(NULL));
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_ringbuf_space(NULL));
    MDRV_TEST_ASSERT_TRUE(mdrv_ringbuf_is_empty(NULL));
    MDRV_TEST_ASSERT_TRUE(mdrv_ringbuf_is_full(NULL));
    MDRV_TEST_ASSERT_FALSE(mdrv_ringbuf_push(NULL, 0x11U));
    MDRV_TEST_ASSERT_FALSE(mdrv_ringbuf_pop(NULL, &byte_out));
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_ringbuf_read(NULL, dst, sizeof(dst)));

    MDRV_TEST_ASSERT_TRUE(mdrv_ringbuf_init(&rb, storage, sizeof(storage)));
    MDRV_TEST_ASSERT_TRUE(mdrv_ringbuf_push(&rb, 0x42U));
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_ringbuf_read(&rb, NULL, sizeof(dst)));
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_ringbuf_read(&rb, dst, 0U));
    MDRV_TEST_ASSERT_EQ_SIZE(1U, mdrv_ringbuf_count(&rb));
}

static void test_ringbuf_full_capacity_and_overflow(void) {
    uint8_t storage[8] = {0U};
    uint8_t val = 0U;
    mdrv_ringbuf_t rb;

    MDRV_TEST_ASSERT_TRUE(mdrv_ringbuf_init(&rb, storage, sizeof(storage)));
    MDRV_TEST_ASSERT_TRUE(mdrv_ringbuf_is_empty(&rb));
    MDRV_TEST_ASSERT_FALSE(mdrv_ringbuf_is_full(&rb));
    MDRV_TEST_ASSERT_EQ_SIZE(sizeof(storage), mdrv_ringbuf_space(&rb));

    for (uint8_t i = 0U; i < 8U; i++) {
        MDRV_TEST_ASSERT_TRUE(mdrv_ringbuf_push(&rb, (uint8_t)(0x10U + i)));
        MDRV_TEST_ASSERT_EQ_SIZE((size_t)i + 1U, mdrv_ringbuf_count(&rb));
        MDRV_TEST_ASSERT_EQ_SIZE(sizeof(storage) - ((size_t)i + 1U), mdrv_ringbuf_space(&rb));
    }

    MDRV_TEST_ASSERT_TRUE(mdrv_ringbuf_is_full(&rb));
    MDRV_TEST_ASSERT_FALSE(mdrv_ringbuf_is_empty(&rb));
    MDRV_TEST_ASSERT_FALSE(mdrv_ringbuf_push(&rb, 0xFFU));
    MDRV_TEST_ASSERT_EQ_SIZE(8U, mdrv_ringbuf_count(&rb));

    for (uint8_t i = 0U; i < 8U; i++) {
        val = 0U;
        MDRV_TEST_ASSERT_TRUE(mdrv_ringbuf_pop(&rb, &val));
        MDRV_TEST_ASSERT_EQ_U32((uint32_t)(0x10U + i), (uint32_t)val);
    }

    MDRV_TEST_ASSERT_TRUE(mdrv_ringbuf_is_empty(&rb));
    MDRV_TEST_ASSERT_FALSE(mdrv_ringbuf_is_full(&rb));
    MDRV_TEST_ASSERT_FALSE(mdrv_ringbuf_pop(&rb, &val));
}

static void test_ringbuf_single_byte_wraps_cleanly(void) {
    uint8_t cell = 0U;
    uint8_t out = 0U;
    mdrv_ringbuf_t rb;

    MDRV_TEST_ASSERT_TRUE(mdrv_ringbuf_init(&rb, &cell, 1U));
    for (uint8_t cycle = 0U; cycle < 4U; cycle++) {
        uint8_t expected = (uint8_t)(0xA0U + cycle);
        MDRV_TEST_ASSERT_TRUE(mdrv_ringbuf_push(&rb, expected));
        MDRV_TEST_ASSERT_TRUE(mdrv_ringbuf_is_full(&rb));
        MDRV_TEST_ASSERT_FALSE(mdrv_ringbuf_push(&rb, 0x00U));
        MDRV_TEST_ASSERT_TRUE(mdrv_ringbuf_pop(&rb, &out));
        MDRV_TEST_ASSERT_EQ_U32((uint32_t)expected, (uint32_t)out);
        MDRV_TEST_ASSERT_TRUE(mdrv_ringbuf_is_empty(&rb));
    }
}

static void test_ringbuf_wraparound_fifo_and_discard(void) {
    uint8_t storage[5] = {0U};
    uint8_t out = 0U;
    mdrv_ringbuf_t rb;

    MDRV_TEST_ASSERT_TRUE(mdrv_ringbuf_init(&rb, storage, sizeof(storage)));

    for (uint8_t i = 0U; i < 4U; i++) {
        MDRV_TEST_ASSERT_TRUE(mdrv_ringbuf_push(&rb, i));
    }
    MDRV_TEST_ASSERT_TRUE(mdrv_ringbuf_pop(&rb, &out));
    MDRV_TEST_ASSERT_EQ_U32(0U, (uint32_t)out);
    MDRV_TEST_ASSERT_TRUE(mdrv_ringbuf_pop(&rb, &out));
    MDRV_TEST_ASSERT_EQ_U32(1U, (uint32_t)out);

    /* Next pushes wrap head past storage end while preserving tail at index 2 */
    MDRV_TEST_ASSERT_TRUE(mdrv_ringbuf_push(&rb, 4U));
    MDRV_TEST_ASSERT_TRUE(mdrv_ringbuf_push(&rb, 5U));
    MDRV_TEST_ASSERT_TRUE(mdrv_ringbuf_push(&rb, 6U));
    MDRV_TEST_ASSERT_TRUE(mdrv_ringbuf_is_full(&rb));

    /* Pop with NULL destination discards oldest element cleanly */
    MDRV_TEST_ASSERT_TRUE(mdrv_ringbuf_pop(&rb, NULL));
    MDRV_TEST_ASSERT_EQ_SIZE(4U, mdrv_ringbuf_count(&rb));

    for (uint8_t expected = 3U; expected <= 6U; expected++) {
        MDRV_TEST_ASSERT_TRUE(mdrv_ringbuf_pop(&rb, &out));
        MDRV_TEST_ASSERT_EQ_U32((uint32_t)expected, (uint32_t)out);
    }
    MDRV_TEST_ASSERT_TRUE(mdrv_ringbuf_is_empty(&rb));
    MDRV_TEST_ASSERT_FALSE(mdrv_ringbuf_pop(&rb, NULL));
}

static void test_ringbuf_batch_read_partial_wrap_and_reset(void) {
    uint8_t storage[8] = {0U};
    uint8_t dst1[4] = {0U};
    uint8_t dst2[6] = {0xEEU, 0xEEU, 0xEEU, 0xEEU, 0xEEU, 0xEEU};
    const uint8_t exp1[4] = {0xB5U, 0xB6U, 0xB7U, 0xB8U};
    const uint8_t exp2[2] = {0xB9U, 0xBAU};
    mdrv_ringbuf_t rb;

    MDRV_TEST_ASSERT_TRUE(mdrv_ringbuf_init(&rb, storage, sizeof(storage)));
    for (uint8_t i = 0U; i < 6U; i++) {
        MDRV_TEST_ASSERT_TRUE(mdrv_ringbuf_push(&rb, (uint8_t)(0xB0U + i)));
    }
    MDRV_TEST_ASSERT_EQ_SIZE(5U, mdrv_ringbuf_read(&rb, dst2, 5U));
    MDRV_TEST_ASSERT_EQ_SIZE(1U, mdrv_ringbuf_count(&rb));

    /* Advance tail to index 5 and wrap 6 new bytes [0xB5..0xBA] across physical boundary */
    for (uint8_t i = 6U; i < 11U; i++) {
        MDRV_TEST_ASSERT_TRUE(mdrv_ringbuf_push(&rb, (uint8_t)(0xB0U + i)));
    }
    MDRV_TEST_ASSERT_EQ_SIZE(6U, mdrv_ringbuf_count(&rb));

    uint8_t reset_buf[6] = {0U};
    for (size_t i = 0U; i < sizeof(dst2); i++) {
        dst2[i] = 0xEEU;
    }

    MDRV_TEST_ASSERT_EQ_SIZE(4U, mdrv_ringbuf_read(&rb, dst1, sizeof(dst1)));
    MDRV_TEST_ASSERT_MEM_EQ(exp1, dst1, sizeof(exp1));
    MDRV_TEST_ASSERT_EQ_SIZE(2U, mdrv_ringbuf_read(&rb, dst2, sizeof(dst2)));
    MDRV_TEST_ASSERT_MEM_EQ(exp2, dst2, sizeof(exp2));
    MDRV_TEST_ASSERT_EQ_U32(0xEEU, (uint32_t)dst2[2]);
    MDRV_TEST_ASSERT_TRUE(mdrv_ringbuf_is_empty(&rb));

    /* Reset mid-wrap restores full usable capacity */
    MDRV_TEST_ASSERT_TRUE(mdrv_ringbuf_init(&rb, reset_buf, sizeof(reset_buf)));
    MDRV_TEST_ASSERT_TRUE(mdrv_ringbuf_push(&rb, 1U));
    MDRV_TEST_ASSERT_TRUE(mdrv_ringbuf_push(&rb, 2U));
    mdrv_ringbuf_reset(&rb);
    MDRV_TEST_ASSERT_EQ_SIZE(0U, mdrv_ringbuf_count(&rb));
    MDRV_TEST_ASSERT_EQ_SIZE(sizeof(reset_buf), mdrv_ringbuf_space(&rb));
    MDRV_TEST_ASSERT_TRUE(mdrv_ringbuf_push(&rb, 99U));
    MDRV_TEST_ASSERT_EQ_SIZE(1U, mdrv_ringbuf_read(&rb, dst1, 1U));
    MDRV_TEST_ASSERT_EQ_U32(99U, (uint32_t)dst1[0]);
}

int main(void) {
    const mdrv_test_case_t cases[] = {
        {"ringbuf_init_and_null_safety", test_ringbuf_init_and_null_safety},
        {"ringbuf_full_capacity_and_overflow", test_ringbuf_full_capacity_and_overflow},
        {"ringbuf_single_byte_wraps_cleanly", test_ringbuf_single_byte_wraps_cleanly},
        {"ringbuf_wraparound_fifo_and_discard", test_ringbuf_wraparound_fifo_and_discard},
        {"ringbuf_batch_read_partial_wrap_and_reset", test_ringbuf_batch_read_partial_wrap_and_reset},
    };
    return mdrv_test_run_all(cases, sizeof(cases) / sizeof(cases[0]), "core_ringbuf_c11");
}
