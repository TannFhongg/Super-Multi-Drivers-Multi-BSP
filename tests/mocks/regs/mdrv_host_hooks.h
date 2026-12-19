#ifndef MDRV_HOST_HOOKS_H
#define MDRV_HOST_HOOKS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MDRV_HOST_HOOKS_LOG_CAP 128U
#define MDRV_HOST_HOOK_OP_NUM 9U

typedef enum {
    MDRV_HOST_HOOK_NVIC_ENABLE_IRQ = 0,
    MDRV_HOST_HOOK_NVIC_DISABLE_IRQ = 1,
    MDRV_HOST_HOOK_NVIC_SET_PRIORITY = 2,
    MDRV_HOST_HOOK_NVIC_CLEAR_PENDING = 3,
    MDRV_HOST_HOOK_NVIC_SET_PRIORITY_GROUPING = 4,
    MDRV_HOST_HOOK_NVIC_SYSTEM_RESET = 5,
    MDRV_HOST_HOOK_CACHE_CLEAN = 6,
    MDRV_HOST_HOOK_CACHE_INVALIDATE = 7,
    MDRV_HOST_HOOK_CACHE_CLEAN_INVALIDATE = 8
} mdrv_host_hook_op_t;

typedef struct {
    mdrv_host_hook_op_t op;
    uint32_t irqn;
    uint32_t priority_group;
    uintptr_t cache_addr;
    size_t cache_len;
    uint8_t priority;
} mdrv_host_hook_entry_t;

typedef struct {
    uint32_t nvic_enable_irq_count;
    uint32_t nvic_disable_irq_count;
    uint32_t nvic_set_priority_count;
    uint32_t nvic_clear_pending_count;
    uint32_t nvic_set_priority_grouping_count;
    uint32_t nvic_system_reset_count;
    uint32_t cache_clean_count;
    uint32_t cache_invalidate_count;
    uint32_t cache_clean_invalidate_count;
    uint32_t total_count;
    mdrv_host_hook_entry_t last_call;
    mdrv_host_hook_entry_t last_nvic_call;
    mdrv_host_hook_entry_t last_cache_call;
    bool has_last_call;
    bool has_last_nvic_call;
    bool has_last_cache_call;
} mdrv_host_hook_stats_t;

/* Hooks declared by src/port/common/nvic.h under MDRV_HOST_TEST=1 */
void mdrv_host_nvic_enable_irq(uint32_t irqn);
void mdrv_host_nvic_disable_irq(uint32_t irqn);
void mdrv_host_nvic_set_priority(uint32_t irqn, uint8_t priority);
void mdrv_host_nvic_clear_pending(uint32_t irqn);
void mdrv_host_nvic_set_priority_grouping(uint32_t priority_group);
void mdrv_host_nvic_system_reset(void);

/* Hooks declared by src/port/common/cache.h under MDRV_HOST_TEST=1 */
void mdrv_host_cache_clean(const void *addr, size_t len);
void mdrv_host_cache_invalidate(const void *addr, size_t len);
void mdrv_host_cache_clean_invalidate(const void *addr, size_t len);

/* Inspection & reset helpers for deterministic host unit tests */
void mdrv_host_hooks_reset(void);
void mdrv_host_hooks_get_stats(mdrv_host_hook_stats_t *out);
uint32_t mdrv_host_hooks_op_count(mdrv_host_hook_op_t op);
uint32_t mdrv_host_hooks_total_count(void);
size_t mdrv_host_hooks_log_count(void);
bool mdrv_host_hooks_log_overflowed(void);
bool mdrv_host_hooks_log_get(size_t index, mdrv_host_hook_entry_t *out);
bool mdrv_host_hooks_last_call(mdrv_host_hook_entry_t *out);
bool mdrv_host_hooks_last_nvic_call(mdrv_host_hook_entry_t *out);
bool mdrv_host_hooks_last_cache_call(mdrv_host_hook_entry_t *out);

#ifdef __cplusplus
}
#endif

#endif /* MDRV_HOST_HOOKS_H */
