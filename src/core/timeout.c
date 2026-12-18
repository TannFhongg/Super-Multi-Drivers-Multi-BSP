#include "core/timeout.h"

#if defined(__GNUC__) || defined(__clang__)
__attribute__((weak))
#endif
uint32_t mdrv_tick_now_ms(void) {
    return 0U;
}
