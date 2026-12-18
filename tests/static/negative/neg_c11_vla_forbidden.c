// EXPECT_FAIL: variable length array|Wvla
// STD: c11
// FLAGS: -Wvla
#include <stddef.h>

void use_vla(size_t n) {
    char buf[n];
    (void)buf;
}
