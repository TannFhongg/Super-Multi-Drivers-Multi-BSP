# REQ-QA-DRV-003 — P1 Backend Review Findings, Portable Driver Defects, and Backend Test Wiring

- **From**: A3 (Quality)
- **To**: A2 (Drivers)
- **Phase**: P1 Vertical slice
- **Priority**: High (blocks P1 acceptance and real-backend coverage)
- **Status**: Closed. [A2 documented the fixes](../handoff/A2-P1.md) and [A3 accepted the regression results](../handoff/A3-P1.md) in section 12 of each handoff.
- **Reviewed A2 commit**: `64d5e81` (combined in isolated scratch with base `0d870fb`,
  A1 `b814f1c`, A3 `ed85321` + QA support `88e2374` / `4f5c733`)

---

## 1. QA Infrastructure Now Available (A3-owned)

- `88e2374`: shadow CMSIS headers now define every vendored bit alias/field value
  (`USART_CR1_PCE/PS/PEIE/M/M0/M1`, `USART_CR2_STOP_1`, `USART_ICR_*CF`,
  `DMA_SxCR_*`, `DMA_SxFCR_DMDIS/FTH_0`, ...), verified by
  `tests/unit/tools/test_shadow_cmsis_sync.py`. Shadow DMA banks mirror real address
  arithmetic (F1 channel stride `0x14`; F4/H7 `DMA2 = DMA1 + 0x400`, stream stride
  `0x18`; H7 `DMAMUX1 = DMA1 + 0x800`, `ChannelStatus = DMAMUX1 + 0x80`).
  `mdrv_reg_shim_set_bounds()` refuses out-of-bank accesses without touching host
  memory; shadow attach registers its bank.
- `4f5c733`: `mdrv_add_backend_test(target family ...)` in `tests/CMakeLists.txt`
  compiles real `src/port/<family>` sources with `mdrv_add_port_test` + shadow CMSIS
  (no fake ports) and links `mdrv_shadow_<family>`. QA self-tests live in
  `tests/mocks/regs/backends/test_port_backend.c` + `backend_test_support.{h,c}` and
  are skipped cleanly when backend sources are absent.
- Result in scratch overlay: all 15 real backend `.c` files compile clean under strict
  `-std=c11 -Werror` with the shadow CMSIS headers. Self-test summaries on `64d5e81`:
  - F1: 19/21 passed; fails `format_8E1`, `format_8O1`.
  - F4: 19/22 passed; fails `dma_fcr_direct_mode`, `format_8E1`, `format_8O1`.
  - H7: 17/22 passed; fails `dma_fcr_direct_mode`, `format_8E1`, `format_8O1`,
    `format_7E1`, `format_7O1`.

## 2. Backend Defects Found by Real-Backend Shadow Tests

1. **F1/F4 USART v1 `8E1`/`8O1` must select `M=1`** — `src/port/f1/uart_v1.c:96-108`,
   `src/port/f4/uart_v1.c:96-108`: `cr1_format_bits()` sets `PCE`/`PS` but never
   `USART_CR1_M` for 8E1/8O1. RM0008 §27.6.4 / RM0383 §19.6.4: `M=1` selects 9-bit
   words (8 data + parity when `PCE=1`); `M=0` selects 8-bit words (7 data + parity
   when `PCE=1`). Expected `8E1=0x1400`, actual `0x400`; expected `8O1=0x1600`,
   actual `0x600`. `7E1`/`7O1` (M=0+PCE=1) are correct on F1/F4. Fix the wrong
   `RM0383 §27.6.4` comment in `uart_v1.c:105`.
2. **H7 USART v2 `8E/O` vs `7E/O` `M[1:0]` swapped** — `src/port/h7/uart_v2.c:149-168`:
   RM0433 §48.5.3/Table 408 requires `8E1/8O1 -> M[1:0]=01` (`USART_CR1_M0`),
   `7E1/7O1 -> M[1:0]=00` (8-bit word = 7 data + parity), `7N1 -> M[1:0]=10`
   (`USART_CR1_M1`), `8N1/8N2 -> 00`. Current code sets `M0` for 7E/7O and `00` for
   8E/8O (evidence: `8E1` expected `0x1400` actual `0x400`; `7E1` expected `0x400`
   actual `0x1400`; `7O1` expected `0x600` actual `0x1600`).
   Also recheck data masks for 7-bit RX/TX: `uart_v1.c`/`uart_v2.c` return and write
   `& 0x1FFU`; 7-bit formats should mask to 7 data bits (and 8-bit formats to 8 bits)
   according to the selected word length/parity placement.
3. **F4/H7 DMA direct-mode bit inverted** — `src/port/f4/dma_f4.c:189-195`,
   `src/port/h7/dma_h7.c:204-206`, and `docs/hw/dma-map.md` §6: the code writes
   `DMA_SxFCR_DMDIS | DMA_SxFCR_FTH_0` and documents `DMDIS=1` as direct mode.
   RM0383 §9.5.10 / RM0433 §15.5.10: `DMDIS=0` enables direct mode; `DMDIS=1`
   disables direct mode (FIFO mode enabled). Reset value `0x21` already has
   `DMDIS=0`, `FTH=01`. Evidence: test reads FCR `DMDIS` bit = 4 instead of 0.
4. **Bounded `EN=0` before reprogramming missing in DMA `init`/`start`** —
   `dma_f1.c:154-158,223-236`, `dma_f4.c:184-195,271-281`,
   `dma_h7.c:201-210,288-299` clear `EN` then immediately write `CCR/CR`, `NDTR`,
   `PAR/M0AR`. RM0008 §13.3.3, RM0383 §9.3.17, RM0433 §15.3.17 require the channel to
   read `EN=0` before reconfiguration; `stop` already waits bounded. `init`/`start`
   have no timeout parameter, so this needs an interface decision (A1/A3/A2): either
   a short bounded wait returning an error, or a documented contract change. Do not
   busy-wait unbounded.
5. **DMA deinit never gates controller clock / missing `release_clock` contract** —
   `dma_f1.c:170-181`, `dma_f4.c:208-219`, `dma_h7.c:223-235` never disable the RCC
   clock; `src/dma/dma_port.h:79-82` promises clock gating when the last claimed
   channel is released and references `mdrv_dma_port_release_clock()`, which is not
   declared or implemented anywhere. Implement owner-count-aware clock gating or fix
   the contract/header consistently with A1/A3.
6. **UART init does not enable NVIC line** — `uart_port.h:89-92` states
   `mdrv_uart_port_init()` enables the NVIC line; `uart_v1.c:110-134` and
   `uart_v2.c:170-201` never call `nvic_enable_irq()` (the fake port does, so host
   tests hide the mismatch). Add the NVIC enable in both backends (or update the
   contract/fake consistently) and verify with a shadow NVIC-hook assertion.
7. **Minor**: `src/port/h7/irq_dma.c:1` header comment is a copy of F4 ("F4 DMA1/DMA2"
   and RM0383 references).

## 3. Portable Core / UART Defects (coordinator reproduced; add regressions)

1. **`MDRV_TIMEOUT_FOREVER` in DMA wait** — `src/dma/dma.c:517-519`:
   `if ((timeout_ms == MDRV_TIMEOUT_FOREVER) || expired) return MDRV_ERR_TIMEOUT;`
   returns TIMEOUT on the first poll; should be `(timeout_ms != MDRV_TIMEOUT_FOREVER) &&
   expired`. Add delayed TC (2 polls) + `MDRV_TIMEOUT_FOREVER` test.
2. **Circular bit collision / owner leak** — `src/dma/dma.c:41,213-218,360`:
   `DMA_CIRC_BIT (1<<4)` is stored in `DMA_W_DESC` byte 0, colliding with
   `DMA_DESC_CTRL_POS` (ctrl becomes `0x10`/`0x11`), while `dma_start_gate()` reads
   the bit from `DMA_W_FLAGS` (never set). `mdrv_dma_deinit()` then fails
   `slot_from_desc()` and never releases the owner slot: circular init/deinit/re-init
   returns BUSY. Store circular in flags (or a non-overlapping desc field) and test
   circular init/deinit/re-init same channel.
3. **Width decode includes priority** — `src/dma/dma.c:117-119,402-404,555-556`:
   `desc_get(desc, DMA_DESC_WIDTH_POS)` masks `0xFF`, so priority bits at 26-27 are
   folded into width; 8 items `WIDTH_32` + `PRIO_HIGH` cleans/invalidates 8 bytes
   instead of 32. Mask width to 2 bits. Recheck buffer bounds, alignment, RX
   invalidation, and MEM2MEM source validation/cache clean with non-zero priority.
4. **TX busy/TC state and stale replay** — `src/uart/uart_internal.h:161-187,208-228`,
   `src/uart/uart.c:365-384`: `tx_isr()` clears `F_TX_ACTIVE` and sets `F_TX_WAITTC`
   before TC, so `mdrv_uart_is_busy()`/`uart_dir_check()` report idle while TC is
   pending; `tx_dma_done()` clears `F_TX_DMA` but leaves `F_TX_ACTIVE` set, so a TC
   IRQ re-enters the TXE path and replays stale `txbuf/txpos`. Maintain busy state
   until TC and never re-enter TXE while awaiting TC. Test async 1-byte TX with
   stall=8 (busy true after first IRQ) and DMA TX with delayed TC (no stale replay).
5. **Shared UART NVIC disabled on TX completion** — `uart_internal.h:177-186`:
   `tx_isr()` calls `mdrv_uart_port_irq_enable(&s.ps, false)` unconditionally; this
   masks RX/ring when RX is concurrently active. Keep NVIC enabled while RX/ring is
   active; test concurrent IRQ RX + TX completion.
6. **RX error termination and error-without-RXNE** — `uart_internal.h:313-370`:
   an error byte in an active RX buffer only clears `F_RX_ACTIVE` when the buffer is
   full, so async len=4 with first byte FE stays busy (and can double-callback);
   `rx_isr()` returns on `!got` after `rx_take()` cleared error flags, so errors
   without RXNE are silently dropped; blocking IRQ-mode RX returns TIMEOUT instead of
   the error. Terminate once, return the correct status for async/blocking, avoid
   duplicate callbacks, and handle errors without RXNE. Test len=4 FE async/blocking.
7. **Per-direction DMA flags / global abort flag** — `uart_internal.h:137-158,252-282,
   399-448`: `tx_start_dma()` calls `dma_set(true,false)` and `rx_start_dma()` calls
   `dma_set(false,true)`, clobbering the opposite direction; `tx_dma_done()`,
   `rx_dma_cb()`, and `uart_force_stop()` call `dma_set(false,false)`; `F_ABORTING`
   is global and suppresses the opposite direction callback; `uart_force_stop()`
   ignores `mdrv_dma_abort()` failure (stuck EN) and clears state anyway. Preserve
   the other direction on start/failure/abort/completion, track aborting per
   direction, propagate failed DMA stop/timeout, and validate DMA route/width/buffer
   size to avoid overruns. Test simultaneous TX + RX DMA on separate routes.
8. **F4 UART6 rejected with ARG** — `src/uart/uart.c:42-52`: `uart_id_slot()` checks
   `idx >= MDRV_UART_MAX_INSTANCES` (count 3 on F4) instead of the 8-slot owner-table
   capacity; UART6 (id 6, idx 5) fails ARG, and deinit would also fail to release the
   slot. Validate against the array capacity after `mdrv_uart_port_id_valid()`. Test
   F4 UART6 init/deinit and all family ids.
9. **`MDRV_ENABLE_DMA=0 -Werror` fails** — `src/uart/uart_internal.h:142`:
   `dma_used` is unused when `MDRV_ENABLE_DMA=0` (reproduced on F1/F4/H7:
   `error: unused variable 'dma_used' [-Werror=unused-variable]`). Guard the variable
   and use with `#if MDRV_ENABLE_DMA` (and check for other DMA-off unused warnings).
10. **ADR-0015 release ordering** — `src/dma/dma.c:305-320` releases the owner slot
    before `mdrv_dma_port_deinit()`; `src/uart/uart.c:204-217` releases the UART owner
    slot before `mdrv_uart_port_deinit()`/IRQ source disable. ADR-0015 requires
    masking/clearing stale IRQ state before releasing the slot.
11. **Stale snapshots / double callbacks** — `dma.c:504-520` and `dma.c:583-585`
    load `ps`, call `wait_poll`/`irq_ack` (which can run `mdrv_dma_irq_handler()` and
    update `ps`), then store the stale snapshot back; `uart_internal.h` similarly
    loads `uart_ps_load` outside the lock and calls port functions; `uart_abort_dir()`
    can race an ISR completion and deliver two callbacks. Re-read/update under the
    lock or ensure port state changes are not overwritten.
12. **`examples/dma_mem2mem/main.c` depends on UART** — it includes `mdrv/uart.h` and
    calls `mdrv_uart_init/write/deinit`; root `CMakeLists.txt:371-373` builds it when
    `MDRV_ENABLE_DMA=ON` even with `MDRV_ENABLE_UART=OFF`, causing undefined symbols.
    A3 filed `REQ-QA-ARCH-005` to A1 for CMake gating; A2 may also make the example
    UART-independent when `MDRV_ENABLE_UART=0`.

## 4. A2 Test Review Gaps (`tests/unit/drivers/**`)

- `test_uart_core.c:53-55`: `first_id()` always returns `MDRV_UART1`; UART6 on F4
  (and UART2/3/4/5/7/8) are never tested. Add a per-family instance loop (catches #8).
- No `MDRV_TIMEOUT_FOREVER` delayed-TC test (#1), no circular init/deinit/re-init
  test (#2), width test only uses `WIDTH_16` + `PRIO_MEDIUM` (#3), no delayed USART TC
  after DMA TX (#4), no concurrent TX/RX IRQ test (#5), async RX error test only
  uses len=1 (#6), no simultaneous TX+RX DMA test (#7), no error-without-RXNE test.
- `test_uart_core.c:459`: `MDRV_TEST_ASSERT_TRUE(mdrv_fake_uart_get_stats(...) || true)`
  is tautological; replace with a real assertion.
- `tests/unit/drivers/CMakeLists.txt:16-56` computes `_port_src` but never uses it;
  no real backend tests are built. Wire permanent backend tests with
  `mdrv_add_backend_test()` (available after `4f5c733`) or `mdrv_add_port_test()` +
  `mdrv_shadow_<family>`, using `tests/mocks/regs/backends/test_port_backend.c` as
  the reference for register/IRQ/host-safety assertions.

## 5. Impact

P1 acceptance and real-backend coverage cannot be claimed while these backend and
portable defects remain. A3 has not modified A2 files; please fix and add the
regression tests, then update the handoff with new SHAs.
