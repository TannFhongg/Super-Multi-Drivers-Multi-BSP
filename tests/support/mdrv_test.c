#include "mdrv_test.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct {
    uint32_t seed;
    uint32_t rng_state;
    const char *current_test;
    bool current_failed;
    uint32_t tick_ms;
    uint32_t auto_step_ms;
    uint32_t crit_depth;
    uint32_t crit_max_depth;
    uint32_t crit_underflows;
    uint32_t isr_depth;
} mdrv_test_state_t;

static mdrv_test_state_t g_test_state = {
    .seed = 0x4D445256U,
    .rng_state = 0x4D445256U,
    .current_test = "unstarted",
    .current_failed = false,
    .tick_ms = 0U,
    .auto_step_ms = 0U,
    .crit_depth = 0U,
    .crit_max_depth = 0U,
    .crit_underflows = 0U,
    .isr_depth = 0U,
};

static uint32_t parse_seed_env(uint32_t fallback) {
    const char *raw = getenv("MDRV_TEST_SEED");
    if ((raw == NULL) || (raw[0] == '\0')) {
        return fallback;
    }
    char *end = NULL;
    unsigned long parsed = strtoul(raw, &end, 0);
    if ((end == raw) || (*end != '\0') || (parsed == 0UL)) {
        return fallback;
    }
    return (uint32_t)parsed;
}

void mdrv_test_init(uint32_t default_seed) {
    uint32_t fallback = (default_seed != 0U) ? default_seed : 0x4D445256U;
    uint32_t effective = parse_seed_env(fallback);
    g_test_state.seed = effective;
    g_test_state.rng_state = effective;
}

uint32_t mdrv_test_seed_get(void) {
    return g_test_state.seed;
}

uint32_t mdrv_test_rng_u32(void) {
    uint32_t x = g_test_state.rng_state;
    if (x == 0U) {
        x = 0x4D445256U;
    }
    x ^= x << 13U;
    x ^= x >> 17U;
    x ^= x << 5U;
    g_test_state.rng_state = x;
    return x;
}

void mdrv_test_fail_u32(const char *file, uint32_t line, const char *expr, uint32_t expected,
                        uint32_t actual) {
    g_test_state.current_failed = true;
    (void)fprintf(stderr,
                  "%s:%" PRIu32 ": FAIL [%s] seed=0x%08" PRIX32 " expr='%s' expected=%" PRIu32
                  " (0x%" PRIX32 ") actual=%" PRIu32 " (0x%" PRIX32 ")\n",
                  file, line, g_test_state.current_test, g_test_state.seed, expr, expected,
                  expected, actual, actual);
}

void mdrv_test_fail_i32(const char *file, uint32_t line, const char *expr, int32_t expected,
                        int32_t actual) {
    g_test_state.current_failed = true;
    (void)fprintf(stderr,
                  "%s:%" PRIu32 ": FAIL [%s] seed=0x%08" PRIX32 " expr='%s' expected=%" PRId32
                  " actual=%" PRId32 "\n",
                  file, line, g_test_state.current_test, g_test_state.seed, expr, expected,
                  actual);
}

void mdrv_test_fail_size(const char *file, uint32_t line, const char *expr, size_t expected,
                         size_t actual) {
    g_test_state.current_failed = true;
    (void)fprintf(stderr,
                  "%s:%" PRIu32 ": FAIL [%s] seed=0x%08" PRIX32
                  " expr='%s' expected=%lu actual=%lu\n",
                  file, line, g_test_state.current_test, g_test_state.seed, expr,
                  (unsigned long)expected, (unsigned long)actual);
}

void mdrv_test_fail_msg(const char *file, uint32_t line, const char *expr, const char *msg) {
    g_test_state.current_failed = true;
    (void)fprintf(stderr, "%s:%" PRIu32 ": FAIL [%s] seed=0x%08" PRIX32 " expr='%s': %s\n", file,
                  line, g_test_state.current_test, g_test_state.seed, expr, msg);
}

bool mdrv_test_current_failed(void) {
    return g_test_state.current_failed;
}

void mdrv_test_tick_reset(uint32_t initial_ms) {
    g_test_state.tick_ms = initial_ms;
    g_test_state.auto_step_ms = 0U;
}

uint32_t mdrv_test_tick_get_ms(void) {
    return g_test_state.tick_ms;
}

void mdrv_test_tick_advance_ms(uint32_t delta_ms) {
    g_test_state.tick_ms += delta_ms;
}

void mdrv_test_tick_set_auto_step_ms(uint32_t step_ms) {
    g_test_state.auto_step_ms = step_ms;
}

uint32_t mdrv_test_tick_poll_ms(void) {
    uint32_t now = g_test_state.tick_ms;
    g_test_state.tick_ms += g_test_state.auto_step_ms;
    return now;
}

void mdrv_test_crit_reset(void) {
    g_test_state.crit_depth = 0U;
    g_test_state.crit_max_depth = 0U;
    g_test_state.crit_underflows = 0U;
}

void mdrv_test_crit_enter(void) {
    g_test_state.crit_depth++;
    if (g_test_state.crit_depth > g_test_state.crit_max_depth) {
        g_test_state.crit_max_depth = g_test_state.crit_depth;
    }
}

void mdrv_test_crit_exit(void) {
    if (g_test_state.crit_depth == 0U) {
        g_test_state.crit_underflows++;
        return;
    }
    g_test_state.crit_depth--;
}

uint32_t mdrv_test_crit_depth(void) {
    return g_test_state.crit_depth;
}

uint32_t mdrv_test_crit_max_depth(void) {
    return g_test_state.crit_max_depth;
}

uint32_t mdrv_test_crit_underflows(void) {
    return g_test_state.crit_underflows;
}

bool mdrv_test_crit_is_active(void) {
    return g_test_state.crit_depth > 0U;
}

void mdrv_test_isr_enter(void) {
    g_test_state.isr_depth++;
}

void mdrv_test_isr_exit(void) {
    if (g_test_state.isr_depth > 0U) {
        g_test_state.isr_depth--;
    }
}

bool mdrv_test_in_isr(void) {
    return g_test_state.isr_depth > 0U;
}

void mdrv_test_cb_reset(mdrv_test_cb_rec_t *rec) {
    if (rec == NULL) {
        return;
    }
    rec->count = 0U;
    rec->last_event = 0;
    rec->last_status = 0;
    rec->last_ctx = NULL;
    rec->last_in_isr = false;
    rec->overflow = false;
}

void mdrv_test_cb_record(mdrv_test_cb_rec_t *rec, int32_t event, int32_t status, const void *ctx) {
    if (rec == NULL) {
        return;
    }
    rec->count++;
    if (rec->count > 1U) {
        rec->overflow = true;
    }
    rec->last_event = event;
    rec->last_status = status;
    rec->last_ctx = ctx;
    rec->last_in_isr = mdrv_test_in_isr();
}

uint32_t mdrv_crit_lock(void) {
    uint32_t prev_depth = g_test_state.crit_depth;
    mdrv_test_crit_enter();
    return 0xA5A50000U | (prev_depth & 0x0000FFFFU);
}

void mdrv_crit_unlock(uint32_t key) {
    uint32_t current_depth = g_test_state.crit_depth;
    if (current_depth == 0U) {
        g_test_state.crit_underflows++;
        return;
    }
    uint32_t expected_key = 0xA5A50000U | ((current_depth - 1U) & 0x0000FFFFU);
    if (key != expected_key) {
        g_test_state.crit_underflows++;
    }
    mdrv_test_crit_exit();
}

uint32_t mdrv_tick_now_ms(void) {
    return mdrv_test_tick_poll_ms();
}

int mdrv_test_run_all(const mdrv_test_case_t *cases, size_t count, const char *suite_name) {
    size_t passed = 0U;
    size_t failed = 0U;

    mdrv_test_init(g_test_state.seed);
    (void)printf("[SUITE] %s (%lu tests, seed=0x%08" PRIX32 ")\n", suite_name,
                 (unsigned long)count, g_test_state.seed);

    for (size_t i = 0U; i < count; i++) {
        g_test_state.current_test = cases[i].name;
        g_test_state.current_failed = false;
        mdrv_test_tick_reset(0U);
        mdrv_test_crit_reset();
        g_test_state.isr_depth = 0U;

        cases[i].fn();

        if (!g_test_state.current_failed && (g_test_state.crit_depth != 0U)) {
            mdrv_test_fail_u32(__FILE__, (uint32_t)__LINE__, "crit_depth", 0U,
                               g_test_state.crit_depth);
        }
        if (!g_test_state.current_failed && (g_test_state.crit_underflows != 0U)) {
            mdrv_test_fail_u32(__FILE__, (uint32_t)__LINE__, "crit_underflows", 0U,
                               g_test_state.crit_underflows);
        }

        if (g_test_state.current_failed) {
            failed++;
            (void)printf("  [FAIL] %s\n", cases[i].name);
        } else {
            passed++;
            (void)printf("  [PASS] %s\n", cases[i].name);
        }
    }

    (void)printf("[SUMMARY] %s: %lu passed, %lu failed\n", suite_name, (unsigned long)passed,
                 (unsigned long)failed);
    return (failed == 0U) ? 0 : 1;
}
