#ifndef MDRV_TEST_H
#define MDRV_TEST_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*mdrv_test_fn_t)(void);

typedef struct {
    const char *name;
    mdrv_test_fn_t fn;
} mdrv_test_case_t;

typedef struct {
    uint32_t count;
    int32_t last_event;
    int32_t last_status;
    const void *last_ctx;
    bool last_in_isr;
    bool overflow;
} mdrv_test_cb_rec_t;

/* Runner & deterministic seed */
void mdrv_test_init(uint32_t default_seed);
uint32_t mdrv_test_seed_get(void);
uint32_t mdrv_test_rng_u32(void);
int mdrv_test_run_all(const mdrv_test_case_t *cases, size_t count, const char *suite_name);

/* Internal assertion failure reporter */
void mdrv_test_fail_u32(const char *file, uint32_t line, const char *expr, uint32_t expected,
                        uint32_t actual);
void mdrv_test_fail_i32(const char *file, uint32_t line, const char *expr, int32_t expected,
                        int32_t actual);
void mdrv_test_fail_size(const char *file, uint32_t line, const char *expr, size_t expected,
                         size_t actual);
void mdrv_test_fail_msg(const char *file, uint32_t line, const char *expr, const char *msg);
bool mdrv_test_current_failed(void);

/* Deterministic fake tick */
void mdrv_test_tick_reset(uint32_t initial_ms);
uint32_t mdrv_test_tick_get_ms(void);
void mdrv_test_tick_advance_ms(uint32_t delta_ms);
void mdrv_test_tick_set_auto_step_ms(uint32_t step_ms);
uint32_t mdrv_test_tick_poll_ms(void);

/* Critical section nesting and blocking-check tracker */
void mdrv_test_crit_reset(void);
void mdrv_test_crit_enter(void);
void mdrv_test_crit_exit(void);
uint32_t mdrv_test_crit_depth(void);
uint32_t mdrv_test_crit_max_depth(void);
uint32_t mdrv_test_crit_underflows(void);
bool mdrv_test_crit_is_active(void);

/* ISR / callback context recorder */
void mdrv_test_isr_enter(void);
void mdrv_test_isr_exit(void);
bool mdrv_test_in_isr(void);

void mdrv_test_cb_reset(mdrv_test_cb_rec_t *rec);
void mdrv_test_cb_record(mdrv_test_cb_rec_t *rec, int32_t event, int32_t status, const void *ctx);

/* Strong host overrides for A1 portable core platform hooks (ADR-0006) */
uint32_t mdrv_crit_lock(void);
void mdrv_crit_unlock(uint32_t key);
uint32_t mdrv_tick_now_ms(void);

#define MDRV_TEST_ASSERT_TRUE(cond)                                                          \
    do {                                                                                     \
        if (!(cond)) {                                                                       \
            mdrv_test_fail_msg(__FILE__, (uint32_t)__LINE__, #cond, "expected true");        \
            return;                                                                          \
        }                                                                                    \
    } while (0)

#define MDRV_TEST_ASSERT_FALSE(cond)                                                         \
    do {                                                                                     \
        if ((cond)) {                                                                        \
            mdrv_test_fail_msg(__FILE__, (uint32_t)__LINE__, #cond, "expected false");       \
            return;                                                                          \
        }                                                                                    \
    } while (0)

#define MDRV_TEST_ASSERT_EQ_U32(expected, actual)                                            \
    do {                                                                                     \
        uint32_t mdrv_exp_ = (uint32_t)(expected);                                           \
        uint32_t mdrv_act_ = (uint32_t)(actual);                                             \
        if (mdrv_exp_ != mdrv_act_) {                                                        \
            mdrv_test_fail_u32(__FILE__, (uint32_t)__LINE__, #actual, mdrv_exp_, mdrv_act_); \
            return;                                                                          \
        }                                                                                    \
    } while (0)

#define MDRV_TEST_ASSERT_EQ_I32(expected, actual)                                            \
    do {                                                                                     \
        int32_t mdrv_exp_ = (int32_t)(expected);                                             \
        int32_t mdrv_act_ = (int32_t)(actual);                                               \
        if (mdrv_exp_ != mdrv_act_) {                                                        \
            mdrv_test_fail_i32(__FILE__, (uint32_t)__LINE__, #actual, mdrv_exp_, mdrv_act_); \
            return;                                                                          \
        }                                                                                    \
    } while (0)

#define MDRV_TEST_ASSERT_EQ_SIZE(expected, actual)                                           \
    do {                                                                                     \
        size_t mdrv_exp_ = (size_t)(expected);                                               \
        size_t mdrv_act_ = (size_t)(actual);                                                 \
        if (mdrv_exp_ != mdrv_act_) {                                                        \
            mdrv_test_fail_size(__FILE__, (uint32_t)__LINE__, #actual, mdrv_exp_,            \
                                mdrv_act_);                                                  \
            return;                                                                          \
        }                                                                                    \
    } while (0)

#define MDRV_TEST_ASSERT_STATUS(expected, actual) MDRV_TEST_ASSERT_EQ_I32((expected), (actual))

#define MDRV_TEST_ASSERT_NOT_NULL(ptr)                                                       \
    do {                                                                                     \
        if ((ptr) == NULL) {                                                                 \
            mdrv_test_fail_msg(__FILE__, (uint32_t)__LINE__, #ptr, "expected non-NULL");     \
            return;                                                                          \
        }                                                                                    \
    } while (0)

#define MDRV_TEST_ASSERT_NULL(ptr)                                                           \
    do {                                                                                     \
        if ((ptr) != NULL) {                                                                 \
            mdrv_test_fail_msg(__FILE__, (uint32_t)__LINE__, #ptr, "expected NULL");         \
            return;                                                                          \
        }                                                                                    \
    } while (0)

#define MDRV_TEST_ASSERT_MEM_EQ(expected_ptr, actual_ptr, len)                               \
    do {                                                                                     \
        const uint8_t *mdrv_e_ = (const uint8_t *)(expected_ptr);                            \
        const uint8_t *mdrv_a_ = (const uint8_t *)(actual_ptr);                              \
        size_t mdrv_len_ = (size_t)(len);                                                    \
        for (size_t mdrv_i_ = 0U; mdrv_i_ < mdrv_len_; mdrv_i_++) {                          \
            if (mdrv_e_[mdrv_i_] != mdrv_a_[mdrv_i_]) {                                      \
                mdrv_test_fail_u32(__FILE__, (uint32_t)__LINE__, #actual_ptr,                \
                                   (uint32_t)mdrv_e_[mdrv_i_], (uint32_t)mdrv_a_[mdrv_i_]);  \
                return;                                                                      \
            }                                                                                \
        }                                                                                    \
    } while (0)

#ifdef __cplusplus
}
#endif

#endif /* MDRV_TEST_H */
