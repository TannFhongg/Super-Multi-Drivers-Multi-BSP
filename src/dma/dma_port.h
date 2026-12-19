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
 * Resource ownership and IRQ dispatch (REQ-DRV-ARCH-003, ADR-0015): the BSP-owned owner tables live in core/irq_bindings.h (storage
 * in boards/common/irq_bindings.c). src/dma/dma.c binds/releases the owner
 * pointer under a short mdrv_crit_lock(); irq_dma.c calls
 * mdrv_dma_irq_handler(ctrl, raw_channel), which resolves the owner handle.
 * The internal mdrv_dma_start_with_cb()/mdrv_dma_transfer_t contract lives in
 * core/dma_transfer.h (A1-supplied) and is not duplicated here.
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
 * width/priority enumerators valid. Records nothing; returns MDRV_OK or
 * MDRV_ERR_ARG only (ARG-only contract). */
mdrv_status_t mdrv_dma_port_validate(const mdrv_dma_config_t *cfg);

/* Enable the shared controller bus clock (without resetting/disabling it
 * while another owner exists), copy the configuration into *ps and program
 * the static channel selection (F4 CHSEL, H7 DMAMUX1 request, H7 TRBUFF bit
 * 20 for USART/UART request lines per ES0392 2.20.4). Does not enable the
 * channel. Before programming, EN is awaited cleared with a short bounded
 * internal wait; if EN does not clear the function returns
 * MDRV_ERR_TIMEOUT without programming the channel (the portable core rolls
 * back only the new owner slot it took). Returns MDRV_OK, MDRV_ERR_ARG,
 * MDRV_ERR_UNSUPPORTED or MDRV_ERR_TIMEOUT. Must tolerate a spurious IRQ
 * before start (mdrv_dma_port_irq_ack() then returns false). */
mdrv_status_t mdrv_dma_port_init(mdrv_dma_port_state_t *ps, const mdrv_dma_config_t *cfg);

/* Disable the channel/NVIC IRQ and clear flags (must not reset or gate the
 * shared controller clock: another channel on the same controller may still
 * be owned). Called by the portable core with the critical lock released
 * because a register backend may perform a bounded wait for EN=0; a host
 * fake must not be invoked under the critical lock. Safe on an
 * uninitialised *ps. */
void mdrv_dma_port_deinit(mdrv_dma_port_state_t *ps);

/* Gate the shared controller bus clock off. Called by the portable core only
 * when the last owner of controller `ctrl_index` is released by a successful
 * deinit (or a failed-init rollback of its own claim); never called while
 * another owner exists. Must only touch the RCC register (non-blocking, no
 * wait) because the portable core calls it inside the short critical section
 * that also clears the owner slot, keeping the last-owner check and clock
 * gating race-free against a concurrent init. A weak no-op default is
 * provided for host fakes; register backends provide the strong definition. */
void mdrv_dma_port_clock_release(uint32_t ctrl_index);

/* Program direction, addresses, count and control bits, enable the NVIC line
 * and set the channel enable bit following the RM sequence (flags cleared
 * while disabled, EN awaited cleared with a short bounded internal wait
 * before reprogramming). F4 MEM2MEM on DMA1 returns MDRV_ERR_UNSUPPORTED
 * (RM0383 §9.3.6); MEM2MEM with circular returns MDRV_ERR_UNSUPPORTED.
 * For F4/H7 FCR direct mode is selected (DMDIS=0, FTH=01) for peripheral
 * transfers and FIFO mode (DMDIS=1) for MEM2MEM (RM0383 §9.3.6/§9.5.10,
 * RM0433 §15.3.8/§15.5.10: direct mode is forbidden in MEM2MEM). Returns
 * MDRV_OK, MDRV_ERR_ARG, MDRV_ERR_UNSUPPORTED or MDRV_ERR_TIMEOUT (EN did
 * not clear within the bounded wait; the channel was not reprogrammed and
 * remains active/stuck). */
mdrv_status_t mdrv_dma_port_start(mdrv_dma_port_state_t *ps, mdrv_dma_dir_t dir,
                                  const void *mem, uint32_t periph_addr, uint32_t count);

/* Mask the NVIC line for this channel and clear any pending IRQ. Short and
 * safe inside a critical section; used to race-proof abort/deinit against a
 * late IRQ. */
void mdrv_dma_port_irq_disable(mdrv_dma_port_state_t *ps);

/* Disable the channel following the RM sequence (clear EN, wait EN=0 bounded
 * by timeout_ms, clear all channel flags) and mask the NVIC line. Returns
 * MDRV_OK when the channel is disabled and flags were cleared, or
 * MDRV_ERR_TIMEOUT when EN did not clear within timeout_ms (the caller must
 * treat the channel as still active and must not reuse it). On timeout the
 * NVIC line is masked and flags are still cleared best effort. */
mdrv_status_t mdrv_dma_port_stop(mdrv_dma_port_state_t *ps, uint32_t timeout_ms);

/* ISR-side terminal flag inspection and deferred-completion handshake.
 * Reads the channel/stream status flags, may mask the NVIC line / clear EN
 * (never blocks and never waits/polls in a loop: this is also called from the
 * 1 ms SysTick deferred-DMA tick) and returns:
 *   true  — a real terminal event is delivered now with *out_status =
 *           MDRV_OK on TC (non-circular) or MDRV_ERR_DMA on TE/DME/FE. The
 *           backend disables the channel's IRQ and clears EN/flags as needed
 *           so no further terminal event fires; a retry after a deferral
 *           returns true with MDRV_OK or MDRV_ERR_DMA exactly once.
 *   false — no terminal event: spurious IRQ, HT-only, or circular wrap. The
 *           backend clears TCIF/HTIF re-arm flags and keeps the channel
 *           running (circular RX repeats on wrap); *out_status is left
 *           MDRV_OK (the core initializes it to MDRV_OK before every call).
 *   false AND *out_status = MDRV_ERR_TIMEOUT — a real terminal event (TC or
 *           TE/DME/FE) was observed but is DEFERRED because the channel/
 *           stream EN bit is still set (hardware may still access the
 *           buffer). This is the only out-of-band deferral signal: the
 *           backend masks the IRQ and must remember the terminal status in
 *           *ps (or its hardware flags) so a later retry of this function
 *           returns true with MDRV_OK or MDRV_ERR_DMA exactly once after EN
 *           reads 0. Status precedence on the retry: a live TE/DME/FE flag
 *           takes precedence over a saved TC (reported as MDRV_ERR_DMA), and
 *           a saved error status is never downgraded to MDRV_OK when the
 *           hardware error flag has since been cleared. The core marks the
 *           active handle deferred and retries it from
 *           mdrv_dma_deferred_tick() at most once per pending handle per tick,
 *           subject to a rotating budget of 4 port-ack calls per tick (so a
 *           handle is not guaranteed to be retried on every tick, only that
 *           it is visited repeatedly in rotation while EN remains set);
 *           abort/deinit/start cancel the handle marker and stop the channel. */
bool mdrv_dma_port_irq_ack(mdrv_dma_port_state_t *ps, mdrv_status_t *out_status);

/* Called once per iteration of the portable blocking wait loops.
 * Target backends: no-op / compiler barrier (interrupts drive progress). Host
 * fakes may synchronously raise mdrv_dma_irq_handler(). Deferred terminal
 * events (irq_ack returned false with MDRV_ERR_TIMEOUT) are retried by the
 * BSP SysTick hook mdrv_dma_deferred_tick() (implemented in src/dma/dma.c,
 * declared in core/irq_bindings.h), not synthesized from this hook. */
void mdrv_dma_port_wait_poll(mdrv_dma_port_state_t *ps);

/* Cache maintenance (M7 D-cache via src/port/common/cache.h; no-op on M3/M4).
 * No handle argument: the portable core calls these only when
 * MDRV_HAS_DCACHE is 1. Host fakes forward to mdrv_host_cache_*. */
void mdrv_dma_port_cache_clean(const void *addr, size_t len);
void mdrv_dma_port_cache_invalidate(const void *addr, size_t len);

/* Route table (implemented in src/port/<family>/dma_map_<family>.c; static
 * const table from docs/hw/dma-map.md). Returns the default TX/RX route for a
 * UART instance, or false when the instance does not exist on the family. */
bool mdrv_dma_port_map_uart(mdrv_uart_id_t id, mdrv_dir_t dir, mdrv_dma_route_t *out);

/* ------------------------------------------------------------------------- */
/* Portable entry point (implemented in src/dma/dma.c)                        */
/* ------------------------------------------------------------------------- */

/* Portable IRQ entry called by src/port/<family>/irq_dma.c strong handlers.
 * Validates ctrl/raw channel, resolves the owner handle through the BSP
 * owner table and dispatches the terminal event; safe to call with no owner
 * bound (stale IRQ after deinit is a no-op). */
void mdrv_dma_irq_handler(mdrv_dma_ctrl_t ctrl, uint8_t channel);

#ifdef __cplusplus
}
#endif

#endif /* MDRV_DMA_PORT_H */
