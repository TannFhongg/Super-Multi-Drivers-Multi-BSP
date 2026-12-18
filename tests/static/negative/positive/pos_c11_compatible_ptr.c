// STD: c11
#include <stdint.h>

void takes_u32_ptr(uint32_t *ptr);
void good_call(void);

void good_call(void) {
    uint32_t word_val = 0U;
    takes_u32_ptr(&word_val);
}
