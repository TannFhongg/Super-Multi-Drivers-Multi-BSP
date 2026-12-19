/* dma_port.h — private port contract between src/dma/dma.c and the
 * register-level DMA backends in src/port/<family>/.
 *
 * Rules (02_AGENT_DRIVERS.md §3.5, REQ-DRV-QA-001):
 *  - Only <stdint.h>, <stddef.h>, <stdbool.h> and public mdrv/<name>.h headers.
 *  - Link-time symbols (no function-pointer vtable); host tests link a fake
 *    port that implements the same mdrv_dma_port_* symbols.
 *  - One mdrv_dma_port_state_t lives inside the caller-owned mdrv_dma_t
 *    storage; the backend keeps its configuration mirror there. The portable
 *    core keeps all transfer state in the same handle.
 *  - Every register access in backends goes through src/port/common/reg.h.
 *
 * File list compiled by A1's CMake when MDRV_ENABLE_DMA=ON:
 *   src/dma/dma.c
 *   src/port/<family>/dma_<family>.c      (f1 | f4 | h7)
 *   src/port/<family>/dma_map_<family>.c  (f1 | f4 | h7)
 *   src/port/<family>/irq_dma.c           (strong vector glue)
 *
 * Resource ownership and IRQ dispatch (REQ-DRV-ARCH-003):
 *  - src/dma/dma.c keeps a fixed-size claim table (controller x channel/stream)
 *    of the mdrv_dma_t currently owning each hardware channel. It is the only
 *    shared mutable state of the DMA core; it is guarded by mdrv_crit_lock()
 *    and is populated in mdrv_dma_init() and cleared in mdrv_dma_deinit().
 *  - irq_dma.c calls mdrv_dma_irq_handler() (implemented in dma.c) with the
 *    controller and the raw channel/stream number. dma.c resolves the owning
 *    handle through the claim table and calls mdrv_dma_port_irq_ack().
 */
#ifndef MDRV_DMA_PORT_H
#define MDRV_DMA_PORT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "mdrv/dma.h"
#include "mdrv/types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Opaque backend state stored inside the caller-owned mdrv_dma_t handle.
 * Word-only so the handle needs no alignment beyond mdrv_priv_word_t. */
#define MDRV_DMA_PORT_STATE_WORDS 8U

typedef struct {
    uint32_t words[MDRV_DMA_PORT_STATE_WORDS];
} mdrv_dma_port_state_t;

/* Default DMA route for a peripheral request (static table in dma_map_<fam>.c).
 * F1: request is 0 (fixed channel mapping). F4: channel is the stream 0..7 and
 * request is the CHSEL value 0..7. H7: channel is the stream 0..7 and request
 * is the DMAMUX1 request line. */
typedef struct {
    mdrv_dma_ctrl_t ctrl;
    uint8_t channel;
    uint8_t request;
} mdrv_dma_route_t;

/* ------------------------------------------------------------------------- */
/* Backend functions implemented by src/port/<family>/dma_<family>.c         */
/* ------------------------------------------------------------------------- */

/* Validate cfg ranges for the compiled family without touching registers:
 * ctrl < MDRV_DMA_MAX_CONTROLLERS, channel in range (F1: 1..7; F4/H7: 0..7),
 * request in range (F1: ignored; F4: 0..7; H7: 0..115; 0 = no request),
 * width/priority enumerators valid. Returns MDRV_OK or MDRV_ERR_ARG. */
mdrv_status_t mdrv_dma_port_validate(const mdrv_dma_config_t *cfg);

/* Enable the controller bus clock (and reset pulse where the family has one),
 * copy the configuration into *ps and program the static channel selection
 * (F4 CHSEL, H7 DMAMUX1 request). Does not enable the channel. Returns
 * MDRV_OK, MDRV_ERR_ARG or MDRV_ERR_UNSUPPORTED. */
mdrv_status_t mdrv_dma_port_init(mdrv_dma_port_state_t *ps, const mdrv_dma_config_t *cfg);

/* Disable the channel/NVIC IRQ, clear flags and gate the controller clock off
 * when no other claim remains. Safe on an uninitialised *ps (no-op). */
void mdrv_dma_port_deinit(mdrv_dma_port_state_t *ps);

/* Program direction, addresses, count and control bits, enable the NVIC line
 * and set the channel enable bit following the RM sequence (flags cleared
 * while disabled). F4 MEM2MEM on DMA1 returns MDRV_ERR_UNSUPPORTED
 * (RM0383 §9.3.6). Returns MDRV_OK, MDRV_ERR_ARG or MDRV_ERR_UNSUPPORTED;
 * on error the channel stays disabled. */
mdrv_status_t mdrv_dma_port_start(mdrv_dma_port_state_t *ps, mdrv_dma_dir_t dir,
                                  const void *mem, uint32_t periph_addr, uint32_t count);

/* Disable the NVIC line for this channel and clear any pending IRQ (short,
 * safe inside a critical section; used to race-proof abort/deinit). */
void mdrv_dma_port_irq_disable(mdrv_dma_port_state_t *ps);

/* Disable the channel following the RM sequence (clear EN, wait EN=0 bounded
 * by timeout_ms, clear all channel flags) and mask the NVIC line. Best effort:
 * a stuck EN bit ends the wait at timeout_ms. */
void mdrv_dma_port_stop(mdrv_dma_port_state_t *ps, uint32_t timeout_ms);

/* ISR-side flag inspection: reads the channel flags, clears the terminal
 * flags for this channel/stream (individual TC/HT/TE/DME/FE bits, never CGIF
 * while active on F1: ES096 §2.4.1) and returns:
 *   MDRV_EVENT_COMPLETE with *out_status = MDRV_OK on TC,
 *   MDRV_EVENT_ERROR    with *out_status = MDRV_ERR_DMA on TE/DME/FE,
 *   MDRV_EVENT_NONE     when no terminal flag is pending (spurious IRQ).
 * On circular mode the backend clears EN on completion so the channel does
 * not keep running after the single terminal event. Must not block. */
mdrv_xfer_event_t mdrv_dma_port_irq_ack(mdrv_dma_port_state_t *ps, mdrv_status_t *out_status);

/* Called once per iteration of the portable blocking wait loops.
 * Target backends: compiler barrier / no-op (real interrupts drive progress).
 * Host fakes: may raise mdrv_dma_irq_handler() to simulate completion. */
void mdrv_dma_port_wait_poll(mdrv_dma_port_state_t *ps);

/* Cache maintenance (M7 D-cache via src/port/common/cache.h; no-op on M3/M4).
 * Called only by the portable core when MDRV_HAS_DCACHE is 1. */
void mdrv_dma_port_cache_clean(const void *addr, size_t len);
void mdrv_dma_port_cache_invalidate(const void *addr, size_t len);

/* Route table (implemented in src/port/<family>/dma_map_<family>.c; static
 * const table from docs/hw/dma-map.md). Returns the default TX/RX route for a
 * UART instance, or false when the instance does not exist on the family. */
bool mdrv_dma_port_map_uart(mdrv_uart_id_t id, mdrv_dir_t dir, mdrv_dma_route_t *out);

/* ------------------------------------------------------------------------- */
/* Portable entry points (implemented in src/dma/dma.c)                       */
/* ------------------------------------------------------------------------- */

/* Internal DMA start with a per-transfer completion callback override.
 * Used by peripheral drivers (src/uart/uart.c) bound to an already
 * initialised mdrv_dma_t. Same validation/status as mdrv_dma_start(); the
 * override cb/ctx (may be NULL) replaces cfg.cb for this transfer only.
 * Also declared in src/uart/uart_port.h because the layering checker forbids
 * src/uart/ from including src/dma/<periph>_port.h (REQ-DRV-ARCH-003). */
mdrv_status_t mdrv_dma_start_with_cb(mdrv_dma_t *d, mdrv_dma_dir_t dir, const void *mem,
                                     uint32_t periph_addr, size_t count, mdrv_dma_cb_t cb,
                                     void *ctx);

/* Portable IRQ entry called by src/port/<family>/irq_dma.c strong handlers.
 * Resolves the owner handle for (ctrl, channel) and dispatches the terminal
 * event; safe to call when no handle is bound. */
void mdrv_dma_irq_handler(mdrv_dma_ctrl_t ctrl, uint8_t channel);

#ifdef __cplusplus
}
#endif

#endif /* MDRV_DMA_PORT_H */
