/**
 * @file core/crit.h
 * @brief RTOS-agnostic critical-section hooks and IRQ-safety helpers.
 *
 * The portable core never touches CMSIS. It calls two weak hooks:
 * - `mdrv_crit_lock()` / `mdrv_crit_unlock(key)` — short interrupt masking.
 * - `mdrv_tick_now_ms()` — millisecond tick (see core/timeout.h).
 *
 * The board BSP (or an RTOS port) provides strong definitions. The weak
 * defaults in core/crit.c are no-ops so host builds and unit tests link
 * without a platform; firmware must override them (ADR-0006).
 */
#ifndef CORE_CRIT_H
#define CORE_CRIT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Saved interrupt state returned by @ref mdrv_crit_lock. */
typedef uint32_t mdrv_crit_key_t;

/**
 * @brief Enter a short critical section and return the previous IRQ state.
 *
 * Must not be held across hardware waits or blocking calls. Nesting is
 * allowed: each lock must be paired with one unlock with its key.
 *
 * @return Opaque key to pass to @ref mdrv_crit_unlock.
 * @note ISR-safe, task-safe, not reentrant in the sense of nesting is allowed.
 */
mdrv_crit_key_t mdrv_crit_lock(void);

/**
 * @brief Leave a critical section restoring the saved IRQ state.
 *
 * @param key Value returned by the matching @ref mdrv_crit_lock.
 * @note ISR-safe, task-safe.
 */
void mdrv_crit_unlock(mdrv_crit_key_t key);

#ifdef __cplusplus
}
#endif

#endif /* CORE_CRIT_H */
