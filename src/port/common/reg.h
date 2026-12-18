/* reg.h — register access helpers for all src/port/ code.
 *
 * Every peripheral register read/write/read-modify-write in src/port/ must go
 * through these helpers (00_SHARED_CONTEXT.md §4, 02_AGENT_DRIVERS.md §3.1):
 *  - `volatile` is preserved on every access;
 *  - no struct overlay or bitfield is used to describe register layout;
 *  - under MDRV_HOST_TEST the helpers delegate to Agent 3's register shim
 *    (tests/mocks/regs/mdrv_reg_shim.h) so ordered access sequences can be logged
 *    and hardware behaviour simulated on the host;
 *  - no memory barrier is implicit; callers that need ordering use CMSIS-Core
 *    __DSB()/__DMB()/__ISB() explicitly at the point of ordering.
 */
#ifndef MDRV_PORT_COMMON_REG_H
#define MDRV_PORT_COMMON_REG_H

#include <stdint.h>

#if defined(MDRV_HOST_TEST) && MDRV_HOST_TEST
#include "mdrv_reg_shim.h"
#endif

/* Read a 32-bit register. */
static inline uint32_t reg_read32(const volatile uint32_t *addr)
{
#if defined(MDRV_HOST_TEST) && MDRV_HOST_TEST
    return mdrv_reg_shim_read32(addr);
#else
    return *addr;
#endif
}

/* Write a 32-bit register. */
static inline void reg_write32(volatile uint32_t *addr, uint32_t value)
{
#if defined(MDRV_HOST_TEST) && MDRV_HOST_TEST
    mdrv_reg_shim_write32(addr, value);
#else
    *addr = value;
#endif
}

/* Read-modify-write: one read, clear `clear_mask`, then set `set_mask`, one write.
 * Bits present in both masks end up set (set wins). */
static inline void reg_rmw32(volatile uint32_t *addr, uint32_t clear_mask, uint32_t set_mask)
{
#if defined(MDRV_HOST_TEST) && MDRV_HOST_TEST
    mdrv_reg_shim_rmw32(addr, clear_mask, set_mask);
#else
    uint32_t value = *addr;
    value = (value & ~clear_mask) | set_mask;
    *addr = value;
#endif
}

/* Set the bits in `mask` (all other bits unchanged). */
static inline void reg_set_bits32(volatile uint32_t *addr, uint32_t mask)
{
    reg_rmw32(addr, 0U, mask);
}

/* Clear the bits in `mask` (all other bits unchanged). */
static inline void reg_clear_bits32(volatile uint32_t *addr, uint32_t mask)
{
    reg_rmw32(addr, mask, 0U);
}

/* Read only the bits selected by `mask`. */
static inline uint32_t reg_read_masked32(const volatile uint32_t *addr, uint32_t mask)
{
    return reg_read32(addr) & mask;
}

/* Replace the bits selected by `mask` with the corresponding bits of `value`. */
static inline void reg_write_masked32(volatile uint32_t *addr, uint32_t mask, uint32_t value)
{
    reg_rmw32(addr, mask, value & mask);
}

/* Poll until `(reg & mask) == expected` or `timeout_ms` elapses.
 * This helper has no time source of its own: the caller passes a tick function
 * (for example `board_tick_ms`) so the wait stays RTOS-agnostic and testable
 * with a fake tick.  Returns 1 when the condition was met, 0 on timeout.
 * timeout_ms == 0 performs exactly one check without waiting. */
typedef uint32_t (*reg_tick_fn_t)(void);

static inline uint8_t reg_wait_bits32(const volatile uint32_t *addr, uint32_t mask,
                                      uint32_t expected, uint32_t timeout_ms,
                                      reg_tick_fn_t tick_fn)
{
    uint32_t start = (tick_fn != (reg_tick_fn_t)0) ? tick_fn() : 0U;
    for (;;) {
        if ((reg_read32(addr) & mask) == expected) {
            return 1U;
        }
        if ((tick_fn == (reg_tick_fn_t)0) || ((uint32_t)(tick_fn() - start) >= timeout_ms)) {
            return 0U;
        }
    }
}

#endif /* MDRV_PORT_COMMON_REG_H */
