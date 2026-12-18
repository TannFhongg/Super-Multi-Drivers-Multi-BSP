/* nvic.h — Cortex-M NVIC / system control helpers (M3, M4, M7).
 *
 * Thin wrappers over CMSIS-Core NVIC_* functions so drivers never touch the
 * NVIC register block directly.  Priority encoding uses the implemented
 * priority bits (__NVIC_PRIO_BITS, 4 on F1/F4/H7); the value passed to
 * nvic_set_priority() is the raw pre-shifted value accepted by
 * NVIC_SetPriority(), i.e. 0 = highest priority.
 *
 * Under MDRV_HOST_TEST the calls are redirected to test hooks declared below
 * so host tests can record enable/priority state without ARM instructions.
 */
#ifndef MDRV_PORT_COMMON_NVIC_H
#define MDRV_PORT_COMMON_NVIC_H

#include <stdint.h>

#if !(defined(MDRV_HOST_TEST) && MDRV_HOST_TEST)
#include "mdrv_cmsis.h"
#endif

#if defined(MDRV_HOST_TEST) && MDRV_HOST_TEST
void mdrv_host_nvic_enable_irq(uint32_t irqn);
void mdrv_host_nvic_disable_irq(uint32_t irqn);
void mdrv_host_nvic_set_priority(uint32_t irqn, uint8_t priority);
void mdrv_host_nvic_clear_pending(uint32_t irqn);
void mdrv_host_nvic_set_priority_grouping(uint32_t priority_group);
void mdrv_host_nvic_system_reset(void);
#endif

/* Enable the IRQ line `irqn` (CMSIS IRQn_Type value cast to uint32_t). */
static inline void nvic_enable_irq(uint32_t irqn)
{
#if defined(MDRV_HOST_TEST) && MDRV_HOST_TEST
    mdrv_host_nvic_enable_irq(irqn);
#else
    NVIC_EnableIRQ((IRQn_Type)irqn);
#endif
}

/* Disable the IRQ line `irqn`. */
static inline void nvic_disable_irq(uint32_t irqn)
{
#if defined(MDRV_HOST_TEST) && MDRV_HOST_TEST
    mdrv_host_nvic_disable_irq(irqn);
#else
    NVIC_DisableIRQ((IRQn_Type)irqn);
#endif
}

/* Set the priority of `irqn` (0 = highest). */
static inline void nvic_set_priority(uint32_t irqn, uint8_t priority)
{
#if defined(MDRV_HOST_TEST) && MDRV_HOST_TEST
    mdrv_host_nvic_set_priority(irqn, priority);
#else
    NVIC_SetPriority((IRQn_Type)irqn, (uint32_t)priority);
#endif
}

/* Clear a pending IRQ. */
static inline void nvic_clear_pending(uint32_t irqn)
{
#if defined(MDRV_HOST_TEST) && MDRV_HOST_TEST
    mdrv_host_nvic_clear_pending(irqn);
#else
    NVIC_ClearPendingIRQ((IRQn_Type)irqn);
#endif
}

/* Set the priority grouping (AIRCR.PRIGROUP).  Board code owns the global
 * grouping policy; drivers only use it through this helper when required. */
static inline void nvic_set_priority_grouping(uint32_t priority_group)
{
#if defined(MDRV_HOST_TEST) && MDRV_HOST_TEST
    mdrv_host_nvic_set_priority_grouping(priority_group);
#else
    NVIC_SetPriorityGrouping(priority_group);
#endif
}

/* Request a system reset.  Does not return on target hardware. */
static inline void nvic_system_reset(void)
{
#if defined(MDRV_HOST_TEST) && MDRV_HOST_TEST
    mdrv_host_nvic_system_reset();
#else
    NVIC_SystemReset();
#endif
}

#endif /* MDRV_PORT_COMMON_NVIC_H */
