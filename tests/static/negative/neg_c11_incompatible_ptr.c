// EXPECT_FAIL: incompatible|pointer
// STD: c11
#include <stdint.h>

void takes_u32_ptr(uint32_t *ptr);

void bad_call(void) {
    uint8_t byte_val = 0U;
    takes_u32_ptr(&byte_val);
}
