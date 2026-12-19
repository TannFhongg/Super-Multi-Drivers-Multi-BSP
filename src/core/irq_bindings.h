/**
 * @file core/irq_bindings.h
 * @brief Private BSP-owned owner-binding tables used by driver IRQ glue.
 *
 * The frozen v0.1 public API has no "register handle for interrupt" call:
 * mdrv_dma_init()/mdrv_uart_init() are the only binding points. The IRQ glue
 * in src/port/<family>/irq_*.c is entered with only the hardware instance, so
 * portable drivers publish the currently bound caller-owned handle in these
 * tables and the IRQ path looks it up.
 *
 * Ownership rules (ADR-0015):
 * - Storage is explicitly owned by the BSP in boards/common/irq_bindings.c and
 *   is zero-initialised (no owner). It is not defined by portable drivers and
 *   never hidden as mutable static state under src/.
 * - Firmware executables link boards/common/irq_bindings.c exactly once via
 *   mdrv_add_board(); host driver tests link it exactly once from their A2
 *   CMake target.
 * - All transfer state stays in the caller-owned mdrv_dma_t / mdrv_uart_t
 *   handle. These arrays hold only owner pointers.
 * - Drivers must validate the family, controller and slot before indexing
 *   (controller 0/1; F1 raw channel 1..7 or F4/H7 stream 0..7; UART slot id-1
 *   after family validation, F4 ids 1, 2 and 6). Updates and lookups use a
 *   short mdrv_crit_lock() critical section; the lock is never held across
 *   hardware waits or callbacks.
 * - Init ordering: publish the owner only for a handle that has passed ARG/
 *   STATE/BUSY validation; a failed port init (or stuck-EN timeout during
 *   init) must clear the slot it set (rollback) before returning.
 * - Owner lifetime: a slot stays bound for the whole initialised lifetime of
 *   the handle, including across mdrv_*_abort() (a successful abort stops the
 *   transfer but keeps the handle initialised and the owner claimed for
 *   reuse). The slot is cleared only on (a) a successful deinit after the
 *   hardware is quiesced (IRQ masked/sources+flags cleared, EN=0 observed),
 *   or (b) failed-init rollback. A stuck-EN stop timeout keeps the slot
 *   claimed and the handle busy; retry a bounded stop later.
 * - Release ordering: mask and clear stale IRQ state (NVIC pending +
 *   peripheral sources/flags) and observe the hardware idle before clearing
 *   the owner slot, so an IRQ handler entered during teardown cannot observe
 *   a released or half-cleared handle. Never clear the slot while an IRQ for
 *   that resource can still fire. Do not report the buffer as reusable or
 *   deliver a terminal callback before the hardware has actually stopped
 *   (EN=0) — otherwise a later retry could still touch the buffer.
 * - Exactly-once notification: terminal events (COMPLETE/ERROR/ABORTED) are
 *   emitted at most once per accepted transfer; a timed-out abort/deinit
 *   emits nothing until a later retry observes EN=0 and then emits ABORTED
 *   once.
 * - A stale IRQ that finds an empty slot is a no-op.
 *
 * This is an internal header under src/core/, not part of the public API.
 */
#ifndef MDRV_CORE_IRQ_BINDINGS_H
#define MDRV_CORE_IRQ_BINDINGS_H

#include "mdrv/compiler.h"
#include "mdrv/dma.h"
#include "mdrv/uart.h"

MDRV_EXTERN_C_BEGIN

/**
 * @brief DMA channel/stream owner slots (BSP storage, zero-initialised).
 *
 * First index is the DMA controller (`0` = DMA1, `1` = DMA2; F1 has only
 * controller 0). Second index is the raw hardware slot: F1 fixed channel
 * `1..7`, or F4/H7 stream `0..7`. F1 slot 0 is unused. A valid slot holds the
 * mdrv_dma_t* whose mdrv_dma_init() claimed the resource, or NULL.
 */
extern mdrv_dma_t *mdrv_dma_owners[2][8];

/**
 * @brief UART instance owner slots (BSP storage, zero-initialised).
 *
 * Index is the validated UART instance id minus 1 (`0..7`: USART1..USART8).
 * On F4 only ids 1, 2 and 6 exist (slots 0, 1 and 5); other slots stay NULL.
 * A valid slot holds the mdrv_uart_t* whose mdrv_uart_init() bound the
 * instance, or NULL.
 */
extern mdrv_uart_t *mdrv_uart_owners[8];

/**
 * @brief BSP 1 ms SysTick service hook for deferred DMA completion.
 *
 * Called from each board's SysTick_Handler() once per 1 ms tick, after the
 * millisecond tick counter has been incremented and only when the firmware is
 * built with MDRV_ENABLE_DMA=1. Implemented by A2 in src/dma/dma.c (not by
 * boards/); the BSP references it through an optional weak symbol so firmware
 * links cleanly until the strong definition is present and a DMA-disabled
 * build never references it.
 *
 * Contract for the implementation (ADR-0015 item 11, REQ-ARCH-DRV-003 §2.6):
 * - Runs in ISR context (SysTick); must not wait, poll busy, or hold
 *   mdrv_crit_lock() across hardware access or callbacks.
 * - Services only transfers that the DMA port backends actually marked as
 *   deferred (e.g. terminal flag observed while the channel/stream EN bit was
 *   still set); never scans all hardware slots looking for idle channels.
 * - Work per tick is bounded (a small fixed number of pending entries per
 *   call); an unbounded scan or retry loop is not allowed.
 * - Maintains exactly-once terminal notification per accepted async transfer.
 * - Clears/cancels pending deferred work on abort, deinit and reuse so a
 *   stale entry can never fire for a new transfer or a released handle.
 * - May deliver the deferred terminal event through the existing portable
 *   handler path once EN reads 0; never invokes user callbacks while holding a
 *   critical section (the portable handler already drops the lock first).
 * - No-op when no transfer is deferred.
 *
 * @note ISR-safe by contract; called only from the BSP tick ISR.
 */
void mdrv_dma_deferred_tick(void);

MDRV_EXTERN_C_END

#endif /* MDRV_CORE_IRQ_BINDINGS_H */
