#ifndef MDRV_REG_SHIM_H
#define MDRV_REG_SHIM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MDRV_REG_SHIM_LOG_CAP 128U

typedef enum {
    MDRV_REG_OP_READ = 0,
    MDRV_REG_OP_WRITE = 1,
    MDRV_REG_OP_RMW = 2
} mdrv_reg_op_t;

typedef struct {
    uintptr_t addr;
    uint32_t value;
    uint32_t clear_mask;
    uint32_t set_mask;
    mdrv_reg_op_t op;
} mdrv_reg_log_entry_t;

typedef uint32_t (*mdrv_reg_read_hook_t)(const volatile uint32_t *addr, uint32_t raw_val,
                                         void *ctx);
typedef void (*mdrv_reg_write_hook_t)(volatile uint32_t *addr, uint32_t new_val, void *ctx);

void mdrv_reg_shim_reset(void);
void mdrv_reg_shim_set_hooks(mdrv_reg_read_hook_t r_hook, mdrv_reg_write_hook_t w_hook, void *ctx);

/* Host-safety guard: when a bounds region is set, reads/writes/rmw to any
 * address outside [base, base + size) are refused without dereferencing host
 * memory and counted by mdrv_reg_shim_oob_count(). Shadow attach functions
 * register their shadow bank here so a backend address calculation that
 * drifts outside the bank cannot touch real host memory. */
void mdrv_reg_shim_set_bounds(const void *base, size_t size);
void mdrv_reg_shim_clear_bounds(void);
size_t mdrv_reg_shim_oob_count(void);

size_t mdrv_reg_shim_log_count(void);
bool mdrv_reg_shim_log_overflowed(void);
bool mdrv_reg_shim_log_get(size_t index, mdrv_reg_log_entry_t *out);

uint32_t mdrv_reg_shim_read32(const volatile uint32_t *addr);
void mdrv_reg_shim_write32(volatile uint32_t *addr, uint32_t value);
void mdrv_reg_shim_rmw32(volatile uint32_t *addr, uint32_t clear_mask, uint32_t set_mask);

#ifdef __cplusplus
}
#endif

#endif /* MDRV_REG_SHIM_H */
