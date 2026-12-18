/**
 * @file core/timeout.h
 * @brief Wrap-safe millisecond deadline helpers (portable, RTOS-agnostic).
 *
 * Timeouts use a 32-bit millisecond tick that may wrap. Always compare with
 * unsigned subtraction: `(now - deadline)` is treated as a signed delta, so
 * `mdrv_timeout_expired(now, deadline)` is correct across a wrap as long as
 * the timeout span is below 2^31 ms (~24.8 days).
 */
#ifndef CORE_TIMEOUT_H
#define CORE_TIMEOUT_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Deadline value produced by @ref mdrv_timeout_start. */
typedef uint32_t mdrv_timeout_t;

/**
 * @brief Compute an absolute deadline from now and a relative timeout.
 *
 * @param now        Current tick in ms (from @ref mdrv_tick_now_ms).
 * @param timeout_ms Relative timeout in ms.
 * @return Deadline tick value; callers handle timeout_ms == 0 separately
 *         (MDRV_TIMEOUT_NONBLOCKING) and MDRV_TIMEOUT_FOREVER separately.
 * @note ISR-safe, task-safe, reentrant.
 */
static inline mdrv_timeout_t mdrv_timeout_start(uint32_t now, uint32_t timeout_ms) {
    return now + timeout_ms;
}

/**
 * @brief `true` once @p now has reached or passed @p deadline.
 *
 * @param now      Current tick in ms.
 * @param deadline Absolute deadline from @ref mdrv_timeout_start.
 * @note ISR-safe, task-safe, reentrant.
 */
static inline bool mdrv_timeout_expired(uint32_t now, mdrv_timeout_t deadline) {
    return (int32_t)(now - deadline) >= 0;
}

/**
 * @brief Remaining milliseconds until @p deadline (0 if already expired).
 *
 * @param now      Current tick in ms.
 * @param deadline Absolute deadline.
 * @note ISR-safe, task-safe, reentrant.
 */
static inline uint32_t mdrv_timeout_remaining(uint32_t now, mdrv_timeout_t deadline) {
    int32_t delta = (int32_t)(deadline - now);
    if (delta <= 0) {
        return 0U;
    }
    return (uint32_t)delta;
}

/**
 * @brief Current millisecond tick from the platform hook.
 *
 * Weak default returns 0 (host without hook). The board BSP provides a strong
 * definition backed by SysTick; host tests provide a fake tick.
 *
 * @note ISR-safe, task-safe, reentrant.
 */
uint32_t mdrv_tick_now_ms(void);

#ifdef __cplusplus
}
#endif

#endif /* CORE_TIMEOUT_H */
