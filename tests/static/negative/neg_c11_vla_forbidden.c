// EXPECT_FAIL: variable\s+length\s+array\s+'buf'|ISO\s+C90\s+forbids\s+variable\s+length\s+array\s+'buf'
// EXPECT_IDENT: buf
// POSITIVE_CONTROL: positive/pos_c11_fixed_array.c
// STD: c11
// FLAGS: -Wvla
#include <stddef.h>

void use_vla(size_t n);

void use_vla(size_t n) {
    char buf[n];
    (void)buf;
}
