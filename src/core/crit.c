#include "core/crit.h"

/*
 * Weak no-op defaults. Firmware boards override these with a PRIMASK-based
 * implementation; host tests override them with the deterministic critical
 * section tracker (see tests/support/mdrv_test.c). See ADR-0006.
 */
#if defined(__GNUC__) || defined(__clang__)
__attribute__((weak))
#endif
mdrv_crit_key_t mdrv_crit_lock(void) {
    return 0U;
}

#if defined(__GNUC__) || defined(__clang__)
__attribute__((weak))
#endif
void mdrv_crit_unlock(mdrv_crit_key_t key) {
    (void)key;
}
