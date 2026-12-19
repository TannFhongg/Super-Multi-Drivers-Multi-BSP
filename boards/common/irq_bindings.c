/*
 * boards/common/irq_bindings.c — BSP-owned zero-initialised IRQ owner tables.
 *
 * Storage for the private driver-to-IRQ owner bindings declared in
 * src/core/irq_bindings.h (ADR-0015). Explicitly owned by the BSP so src/
 * contains no hidden mutable static state. Compiled once into every firmware
 * executable by mdrv_add_board(); host driver tests link this source once from
 * their A2 CMake target.
 *
 * The tables are zero-initialised (no owner). Mutable state is updated only
 * by portable drivers under a short mdrv_crit_lock() critical section.
 */
#include "core/irq_bindings.h"

mdrv_dma_t *mdrv_dma_owners[2][8] = { { 0 } };
mdrv_uart_t *mdrv_uart_owners[8] = { 0 };
