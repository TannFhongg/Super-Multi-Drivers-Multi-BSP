#include "mdrv_host_hooks.h"

#include <string.h>

typedef struct {
    mdrv_host_hook_entry_t entries[MDRV_HOST_HOOKS_LOG_CAP];
    size_t log_count;
    bool overflow;
    uint32_t op_counts[MDRV_HOST_HOOK_OP_NUM];
    uint32_t total_count;
    mdrv_host_hook_entry_t last_call;
    mdrv_host_hook_entry_t last_nvic_call;
    mdrv_host_hook_entry_t last_cache_call;
    bool has_last_call;
    bool has_last_nvic_call;
    bool has_last_cache_call;
} mdrv_host_hooks_state_t;

static mdrv_host_hooks_state_t g_host_hooks;

static bool op_to_index(mdrv_host_hook_op_t op, size_t *out_idx) {
    if ((op < MDRV_HOST_HOOK_NVIC_ENABLE_IRQ) || (op > MDRV_HOST_HOOK_CACHE_CLEAN_INVALIDATE)) {
        return false;
    }
    *out_idx = (size_t)op;
    return *out_idx < MDRV_HOST_HOOK_OP_NUM;
}

static void record_hook(const mdrv_host_hook_entry_t *entry, bool is_cache) {
    size_t op_idx = 0U;
    if (op_to_index(entry->op, &op_idx)) {
        g_host_hooks.op_counts[op_idx]++;
    }
    g_host_hooks.total_count++;
    g_host_hooks.last_call = *entry;
    g_host_hooks.has_last_call = true;
    if (is_cache) {
        g_host_hooks.last_cache_call = *entry;
        g_host_hooks.has_last_cache_call = true;
    } else {
        g_host_hooks.last_nvic_call = *entry;
        g_host_hooks.has_last_nvic_call = true;
    }

    if (g_host_hooks.log_count >= MDRV_HOST_HOOKS_LOG_CAP) {
        g_host_hooks.overflow = true;
        return;
    }
    g_host_hooks.entries[g_host_hooks.log_count] = *entry;
    g_host_hooks.log_count++;
}

static void record_nvic_op(mdrv_host_hook_op_t op, uint32_t irqn, uint32_t priority_group,
                           uint8_t priority) {
    mdrv_host_hook_entry_t entry;
    (void)memset(&entry, 0, sizeof(entry));
    entry.op = op;
    entry.irqn = irqn;
    entry.priority_group = priority_group;
    entry.priority = priority;
    record_hook(&entry, false);
}

static void record_cache_op(mdrv_host_hook_op_t op, const void *addr, size_t len) {
    mdrv_host_hook_entry_t entry;
    (void)memset(&entry, 0, sizeof(entry));
    entry.op = op;
    entry.cache_addr = (uintptr_t)addr;
    entry.cache_len = len;
    record_hook(&entry, true);
}

void mdrv_host_nvic_enable_irq(uint32_t irqn) {
    record_nvic_op(MDRV_HOST_HOOK_NVIC_ENABLE_IRQ, irqn, 0U, 0U);
}

void mdrv_host_nvic_disable_irq(uint32_t irqn) {
    record_nvic_op(MDRV_HOST_HOOK_NVIC_DISABLE_IRQ, irqn, 0U, 0U);
}

void mdrv_host_nvic_set_priority(uint32_t irqn, uint8_t priority) {
    record_nvic_op(MDRV_HOST_HOOK_NVIC_SET_PRIORITY, irqn, 0U, priority);
}

void mdrv_host_nvic_clear_pending(uint32_t irqn) {
    record_nvic_op(MDRV_HOST_HOOK_NVIC_CLEAR_PENDING, irqn, 0U, 0U);
}

void mdrv_host_nvic_set_priority_grouping(uint32_t priority_group) {
    record_nvic_op(MDRV_HOST_HOOK_NVIC_SET_PRIORITY_GROUPING, 0U, priority_group, 0U);
}

void mdrv_host_nvic_system_reset(void) {
    record_nvic_op(MDRV_HOST_HOOK_NVIC_SYSTEM_RESET, 0U, 0U, 0U);
}

void mdrv_host_cache_clean(const void *addr, size_t len) {
    record_cache_op(MDRV_HOST_HOOK_CACHE_CLEAN, addr, len);
}

void mdrv_host_cache_invalidate(const void *addr, size_t len) {
    record_cache_op(MDRV_HOST_HOOK_CACHE_INVALIDATE, addr, len);
}

void mdrv_host_cache_clean_invalidate(const void *addr, size_t len) {
    record_cache_op(MDRV_HOST_HOOK_CACHE_CLEAN_INVALIDATE, addr, len);
}

void mdrv_host_hooks_reset(void) {
    (void)memset(&g_host_hooks, 0, sizeof(g_host_hooks));
}

void mdrv_host_hooks_get_stats(mdrv_host_hook_stats_t *out) {
    if (out == NULL) {
        return;
    }
    (void)memset(out, 0, sizeof(*out));
    out->nvic_enable_irq_count = g_host_hooks.op_counts[MDRV_HOST_HOOK_NVIC_ENABLE_IRQ];
    out->nvic_disable_irq_count = g_host_hooks.op_counts[MDRV_HOST_HOOK_NVIC_DISABLE_IRQ];
    out->nvic_set_priority_count = g_host_hooks.op_counts[MDRV_HOST_HOOK_NVIC_SET_PRIORITY];
    out->nvic_clear_pending_count = g_host_hooks.op_counts[MDRV_HOST_HOOK_NVIC_CLEAR_PENDING];
    out->nvic_set_priority_grouping_count =
        g_host_hooks.op_counts[MDRV_HOST_HOOK_NVIC_SET_PRIORITY_GROUPING];
    out->nvic_system_reset_count = g_host_hooks.op_counts[MDRV_HOST_HOOK_NVIC_SYSTEM_RESET];
    out->cache_clean_count = g_host_hooks.op_counts[MDRV_HOST_HOOK_CACHE_CLEAN];
    out->cache_invalidate_count = g_host_hooks.op_counts[MDRV_HOST_HOOK_CACHE_INVALIDATE];
    out->cache_clean_invalidate_count =
        g_host_hooks.op_counts[MDRV_HOST_HOOK_CACHE_CLEAN_INVALIDATE];
    out->total_count = g_host_hooks.total_count;
    out->last_call = g_host_hooks.last_call;
    out->last_nvic_call = g_host_hooks.last_nvic_call;
    out->last_cache_call = g_host_hooks.last_cache_call;
    out->has_last_call = g_host_hooks.has_last_call;
    out->has_last_nvic_call = g_host_hooks.has_last_nvic_call;
    out->has_last_cache_call = g_host_hooks.has_last_cache_call;
}

uint32_t mdrv_host_hooks_op_count(mdrv_host_hook_op_t op) {
    size_t op_idx = 0U;
    if (!op_to_index(op, &op_idx)) {
        return 0U;
    }
    return g_host_hooks.op_counts[op_idx];
}

uint32_t mdrv_host_hooks_total_count(void) {
    return g_host_hooks.total_count;
}

size_t mdrv_host_hooks_log_count(void) {
    return g_host_hooks.log_count;
}

bool mdrv_host_hooks_log_overflowed(void) {
    return g_host_hooks.overflow;
}

bool mdrv_host_hooks_log_get(size_t index, mdrv_host_hook_entry_t *out) {
    if ((out == NULL) || (index >= g_host_hooks.log_count)) {
        return false;
    }
    *out = g_host_hooks.entries[index];
    return true;
}

bool mdrv_host_hooks_last_call(mdrv_host_hook_entry_t *out) {
    if ((out == NULL) || !g_host_hooks.has_last_call) {
        return false;
    }
    *out = g_host_hooks.last_call;
    return true;
}

bool mdrv_host_hooks_last_nvic_call(mdrv_host_hook_entry_t *out) {
    if ((out == NULL) || !g_host_hooks.has_last_nvic_call) {
        return false;
    }
    *out = g_host_hooks.last_nvic_call;
    return true;
}

bool mdrv_host_hooks_last_cache_call(mdrv_host_hook_entry_t *out) {
    if ((out == NULL) || !g_host_hooks.has_last_cache_call) {
        return false;
    }
    *out = g_host_hooks.last_cache_call;
    return true;
}
