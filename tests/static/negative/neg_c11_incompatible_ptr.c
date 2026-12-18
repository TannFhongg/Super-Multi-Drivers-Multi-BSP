// EXPECT_FAIL: passing\s+argument\s+1\s+of\s+'takes_u32_ptr'\s+from\s+incompatible\s+pointer\s+type|incompatible\s+pointer\s+types\s+passing\s+'uint8_t\s*\*'\s+to\s+parameter\s+of\s+type\s+'uint32_t\s*\*'
// EXPECT_IDENT: takes_u32_ptr
// POSITIVE_CONTROL: positive/pos_c11_compatible_ptr.c
// STD: c11
#include <stdint.h>

void takes_u32_ptr(uint32_t *ptr);
void bad_call(void);

void bad_call(void) {
    uint8_t byte_val = 0U;
    takes_u32_ptr(&byte_val);
}
