#include "mdrv_reg_shim.h"

typedef struct {
    mdrv_reg_log_entry_t entries[MDRV_REG_SHIM_LOG_CAP];
    size_t count;
    bool overflow;
    mdrv_reg_read_hook_t read_hook;
    mdrv_reg_write_hook_t write_hook;
    void *hook_ctx;
} mdrv_reg_shim_state_t;

static mdrv_reg_shim_state_t g_reg_shim;

static void record_op(uintptr_t addr, uint32_t val, uint32_t clear_mask, uint32_t set_mask,
                      mdrv_reg_op_t op) {
    if (g_reg_shim.count >= MDRV_REG_SHIM_LOG_CAP) {
        g_reg_shim.overflow = true;
        return;
    }
    mdrv_reg_log_entry_t *e = &g_reg_shim.entries[g_reg_shim.count];
    e->addr = addr;
    e->value = val;
    e->clear_mask = clear_mask;
    e->set_mask = set_mask;
    e->op = op;
    g_reg_shim.count++;
}

void mdrv_reg_shim_reset(void) {
    g_reg_shim.count = 0U;
    g_reg_shim.overflow = false;
    g_reg_shim.read_hook = NULL;
    g_reg_shim.write_hook = NULL;
    g_reg_shim.hook_ctx = NULL;
}

void mdrv_reg_shim_set_hooks(mdrv_reg_read_hook_t r_hook, mdrv_reg_write_hook_t w_hook, void *ctx) {
    g_reg_shim.read_hook = r_hook;
    g_reg_shim.write_hook = w_hook;
    g_reg_shim.hook_ctx = ctx;
}

size_t mdrv_reg_shim_log_count(void) {
    return g_reg_shim.count;
}

bool mdrv_reg_shim_log_overflowed(void) {
    return g_reg_shim.overflow;
}

bool mdrv_reg_shim_log_get(size_t index, mdrv_reg_log_entry_t *out) {
    if ((out == NULL) || (index >= g_reg_shim.count)) {
        return false;
    }
    *out = g_reg_shim.entries[index];
    return true;
}

uint32_t mdrv_reg_shim_read32(const volatile uint32_t *addr) {
    if (addr == NULL) {
        return 0U;
    }
    uint32_t raw = *addr;
    if (g_reg_shim.read_hook != NULL) {
        raw = g_reg_shim.read_hook(addr, raw, g_reg_shim.hook_ctx);
    }
    record_op((uintptr_t)addr, raw, 0U, 0U, MDRV_REG_OP_READ);
    return raw;
}

void mdrv_reg_shim_write32(volatile uint32_t *addr, uint32_t value) {
    if (addr == NULL) {
        return;
    }
    *addr = value;
    record_op((uintptr_t)addr, value, 0U, 0U, MDRV_REG_OP_WRITE);
    if (g_reg_shim.write_hook != NULL) {
        g_reg_shim.write_hook(addr, value, g_reg_shim.hook_ctx);
    }
}

void mdrv_reg_shim_rmw32(volatile uint32_t *addr, uint32_t clear_mask, uint32_t set_mask) {
    if (addr == NULL) {
        return;
    }
    uint32_t val = *addr;
    if (g_reg_shim.read_hook != NULL) {
        val = g_reg_shim.read_hook(addr, val, g_reg_shim.hook_ctx);
    }
    val = (val & ~clear_mask) | set_mask;
    *addr = val;
    record_op((uintptr_t)addr, val, clear_mask, set_mask, MDRV_REG_OP_RMW);
    if (g_reg_shim.write_hook != NULL) {
        g_reg_shim.write_hook(addr, val, g_reg_shim.hook_ctx);
    }
}
