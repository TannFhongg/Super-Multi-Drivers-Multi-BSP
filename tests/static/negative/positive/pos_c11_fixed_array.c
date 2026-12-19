// STD: c11
// FLAGS: -Wvla
#include <stddef.h>

void use_fixed_array(void);

void use_fixed_array(void) {
    char buf[16];
    (void)buf;
}
