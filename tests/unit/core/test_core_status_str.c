#include "mdrv/status.h"
#include "mdrv_test.h"

#include <limits.h>

typedef struct {
    mdrv_status_t code;
    const char *expected;
} status_str_case_t;

static bool str_eq(const char *a, const char *b) {
    if ((a == NULL) || (b == NULL)) {
        return false;
    }
    size_t i = 0U;
    while ((a[i] != '\0') && (b[i] != '\0')) {
        if (a[i] != b[i]) {
            return false;
        }
        i++;
    }
    return (a[i] == '\0') && (b[i] == '\0');
}

static void test_status_str_all_valid_codes(void) {
    static const status_str_case_t k_valid_cases[] = {
        {MDRV_OK, "MDRV_OK"},
        {MDRV_ERR_ARG, "MDRV_ERR_ARG"},
        {MDRV_ERR_STATE, "MDRV_ERR_STATE"},
        {MDRV_ERR_BUSY, "MDRV_ERR_BUSY"},
        {MDRV_ERR_TIMEOUT, "MDRV_ERR_TIMEOUT"},
        {MDRV_ERR_UNSUPPORTED, "MDRV_ERR_UNSUPPORTED"},
        {MDRV_ERR_NACK, "MDRV_ERR_NACK"},
        {MDRV_ERR_BUS, "MDRV_ERR_BUS"},
        {MDRV_ERR_OVERRUN, "MDRV_ERR_OVERRUN"},
        {MDRV_ERR_FRAMING, "MDRV_ERR_FRAMING"},
        {MDRV_ERR_PARITY, "MDRV_ERR_PARITY"},
        {MDRV_ERR_DMA, "MDRV_ERR_DMA"},
        {MDRV_ERR_ABORTED, "MDRV_ERR_ABORTED"},
    };

    MDRV_TEST_ASSERT_EQ_SIZE((size_t)MDRV_ERR_COUNT,
                             sizeof(k_valid_cases) / sizeof(k_valid_cases[0]));

    for (size_t i = 0U; i < (sizeof(k_valid_cases) / sizeof(k_valid_cases[0])); i++) {
        const char *actual = mdrv_status_str(k_valid_cases[i].code);
        MDRV_TEST_ASSERT_NOT_NULL(actual);
        MDRV_TEST_ASSERT_TRUE(str_eq(actual, k_valid_cases[i].expected));
    }
}

static void test_status_str_invalid_and_negative_codes(void) {
    static const int32_t k_invalid_raw[] = {
        (int32_t)MDRV_ERR_COUNT,
        14,
        255,
        INT32_MAX,
        -1,
        -42,
        INT32_MIN,
    };

    for (size_t i = 0U; i < (sizeof(k_invalid_raw) / sizeof(k_invalid_raw[0])); i++) {
        const char *actual = mdrv_status_str((mdrv_status_t)k_invalid_raw[i]);
        MDRV_TEST_ASSERT_NOT_NULL(actual);
        MDRV_TEST_ASSERT_TRUE(str_eq(actual, "MDRV_ERR_UNKNOWN"));
    }
}

int main(void) {
    const mdrv_test_case_t cases[] = {
        {"status_str_all_valid_codes", test_status_str_all_valid_codes},
        {"status_str_invalid_and_negative_codes", test_status_str_invalid_and_negative_codes},
    };
    return mdrv_test_run_all(cases, sizeof(cases) / sizeof(cases[0]), "core_status_str_c11");
}
