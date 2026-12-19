# Refactor #1 — end of P1 vertical slice (DMA + UART)

- **Status:** Partial — A1-owned review complete on available code; final
  cross-review of A2/A3 P1 code **deferred** because no A2/A3 P1 commits were
  present on `agent/a2-p1` / `agent/a3-p1` at the time of writing (both at
  `0d870fb`).
- **Date:** 2026-12-19
- **Owner:** A1 Architect (gatekeeper for Refactor #1/#2/#final)
- **Scope reviewed:** current `agent/a1-p1` tree: `include/`, `src/core/`,
  `boards/`, `cmake/`, root `CMakeLists.txt`, `docs/design`, `docs/adr`,
  `docs/requests`, and P0 `src/port/common` headers.

## 1. Method

Per `01_AGENT_ARCHITECT.md` §5, Refactor #1 looks for:

1. duplication across `f1` / `f4` / `h7` backends that now reaches the rule of
   three;
2. opportunities to merge `v1` / `v2` IP backends (F1/F4 share USART/SPI/I2C v1;
   H7 uses v2);
3. public API v0.1 inconsistencies observed against driver/hw documentation;
4. technical debt and follow-up plan.

No behaviour-changing refactor is committed in this pass: the P1 driver code
that would justify shared helpers (DMA/UART backends and IRQ glue) is not yet
committed, and P0 BSP/clock behaviour must not regress while P1 is `UNTESTED-HW`.

## 2. Duplication across families (`f1` / `f4` / `h7`)

| Area | Duplication now | Assessment / action |
|---|---|---|
| `boards/*/board.c` bounded spin helper | `spin_until_masked_eq()` is copied in all three board files (3 copies) | Rule-of-three threshold reached. Candidate for a small helper in `src/port/common/reg.h` or `src/core/` once characterization tests cover the clock-fallback paths. Deferred to Refactor #2 (P2) because it touches P0 boot timing and would need host clock probes re-run. |
| `boards/*/board.c` DMA range check | `board_dma_addr_ok()` repeats the NULL/wrap/range skeleton in three files; H7 adds 32-byte alignment and AXI/SRAM windows | The skeleton is 8 lines; a shared range helper would save little and H7's rule is intentionally different (ADR-0004). Keep; revisit if a fourth board is added (P4 porting guide). |
| `boards/*/startup.c` vector tables | Three near-identical vector tables with weak aliases | Generated-table option is P4 porting-guide work; changing now would churn P0 boot code with no behaviour benefit. Keep. |
| CMake P1 source selection | `MDRV_DRIVER_SOURCES` currently lists DMA/UART file patterns in one CMake function | Not yet 3-way duplicated; extend the same function for SPI/I2C/CAN in P2/P3, then consider a data table if the branches grow. |
| `src/port/common/{reg,rcc_periph,nvic,cache}.h` | Single shared copy, no family copies | Good; A2 owns and already covers F1/F4/H7. |

## 3. v1 / v2 merge opportunities (pending A2 P1 code)

- **USART v1 (F1/F4)** and **USART v2 (H7)** are separate IP blocks with
  different registers (`SR/DR/BRR` vs `ISR/ICR/RDR/TDR/PRESC/FIFO`); only the
  baud-rate math helper is shared in concept. A2's `docs/hw/timing-uart.md`
  already specifies one integer contract (ADR-0013) for both. The review should
  check that `src/uart/` holds shared validation/state and that
  `src/port/f1/uart_v1.c` + `src/port/f4/uart_v1.c` do not duplicate the whole
  v1 register implementation beyond instance tables/IRQ numbers. If they do,
  merge the common v1 body behind a family instance table (same IP version
  rule, ADR-0002).
- **DMA backends** (`dma_f1.c`, `dma_f4.c`, `dma_h7.c`) have different channel
  models (fixed channel vs stream+CHSEL vs stream+DMAMUX); only API/state
  validation and cache/event semantics belong in `src/dma/dma.c`. Check for
  duplicated disable-sequence/flag-clear helpers if A2 implements them three
  times; extract only at the third copy.
- **IRQ glue** (`irq_dma.c`, `irq_uart.c`): per-family handler names differ;
  the handler bodies should stay thin calls into a shared
  `mdrv_<p>_irq_handler(id)` and must not duplicate driver logic.

## 4. API v0.1 contract review against current driver/hw usage

The public API is frozen at v0.1.0 (ADR-0008 accepted; no signature changes in
P1 so far). Findings from the P1 review of headers against A2's accepted
`REQ-DRV-ARCH-001/002` answers and hardware notes:

1. **UART baud/oversampling (resolved this phase)**: `mdrv_uart_init` Doxygen
   did not state the oversampling/error rule. ADR-0013 now fixes OVER16-only
   and the exact <= 2 % error bound; `include/mdrv/uart.h` documents it. No
   signature change. A2 to align `docs/hw/open-questions.md` (OQ-10/11).
2. **`mdrv_dma_start` MEM2MEM address direction**: the header says
   `periph_addr` is the memory source for MEM2MEM while `mem` is the DMA
   buffer/destination, but this is easy to misread. Verify against A2's
   `examples/dma_mem2mem/main.c`; if ambiguous, A1 will clarify only the
   Doxygen text (no ABI change).
3. **DMA `mdrv_dma_t` per direction**: consistent with ADR-0003/0004 and
   `REQ-DRV-ARCH-001` §3.4; A2 driver must not rewrite `channel`/`request`.
4. **`*_MAX_INSTANCES` vs instance ids**: the generated `caps.h` note is
   present; A2 drivers must validate by enumerator (e.g. F4 `MDRV_UART6` id 6
   with MAX_INSTANCES 3).
5. **Error precedence / `timeout_ms == 0` / abort / zero-length** remain as
   specified in ADR-0003; runtime verification is deferred to the A2/A3 P1
   test suite review.
6. **Private port headers** (`src/dma/dma_port.h`, `src/uart/uart_port.h`) are
   not public API; A1 will review their include purity and
   `_Static_assert(sizeof(port_state) <= sizeof(priv))` when committed.

## 5. Technical debt and plan

| # | Debt | Owner | Plan / trigger |
|---|---|---|---|
| R1 | A2 P1 code (DMA/UART/backends/IRQ/examples) not yet committed at Refactor #1 | A2 | Reviewed follow-up immediately after A2-P1 lands: run the review checklist below, check v1 duplication and API contract, update this document. |
| R2 | A3 P1 tests/models/golden vectors/coverage not yet committed | A3 | Review test quality/gates and coverage P1 >= 75 % when committed; co-review with A2 driver tests. |
| R3 | Three copies of `spin_until_masked_eq()` in board BSP | A1 | Refactor #2 (P2): extract helper after host clock-probe characterization; no behaviour change. |
| R4 | `REQ-ARCH-DRV-002` open (A2 confirmation of map file names, examples CMake entry) | A2/A1 | Resolve in same file after A2 commits; adjust root CMake if source names differ. |
| R5 | DevEBox H743 schematic (HSE value, LED, USART1 PA9/PA10 routing/USB-UART bridge) unverified in-repo | A2/A1 | A2 updates pinmap/OQ-21; A1 updates ADR-0010 if facts differ. P1 UART remains `UNTESTED-HW`. |
| R6 | `host-test-asan` cannot configure on local Windows MSYS2 GCC; clang-tidy/cppcheck/gcovr absent locally | A3 | Existing P0 environment gap; CI/Linux container must cover. Not a code issue. |
| R7 | CMake example auto-wiring only covers DMA/UART | A1 | Extend for SPI/I2C/CAN in P2/P3 using the same rule; keep A2 `examples/CMakeLists.txt` override. |

## 6. Cross-review checklist for the deferred follow-up

When `agent/a2-p1` and `agent/a3-p1` have commits:

1. overlay each branch in an isolated scratch copy and build all six presets
   with `-DMDRV_WERROR=ON` plus feature-disabled presets;
2. verify ELF symbols: strong `USART*_IRQHandler`, `DMA*_IRQHandler` as `T` and
   vector table entries pointing at them; weak `W` only for disabled/absent
   handlers;
3. inspect `src/port/f1/uart_v1.c` vs `src/port/f4/uart_v1.c` for duplicated
   v1 bodies and `dma_*` backends for repeated disable/clear sequences;
4. confirm public-header usage (no private includes in examples; no `src/`
   mutation of `channel`/`request`; `_Static_assert` handle sizes);
5. run `check_layers.py`, `check_forbidden.py`, `check_complexity.py`,
   `check_analyzed_files.py` (4 DBs), `check_symbols.py`, `size_report.py`,
   `ctest` and coverage; record size/coverage deltas here;
6. update `docs/handoff/A1-P1.md`, `CHANGELOG.md` and this file with the
   reviewed commits.

## 7. Current metrics (A1 tree at Refactor #1 snapshot)

- `check_complexity.py --backend auto`: 0 violations, 115 functions analyzed.
- `check_layers.py` / `check_forbidden.py` / `check_suppressions.py`: 0 violations.
- Six firmware presets build with `-DMDRV_WERROR=ON`; Release blink sizes:
  BluePill 1932 B, BlackPill 2488 B, H743 3404 B (H743 includes +28 B from the
  P1 UART4/5/8 pinmux table; `-lgcc` adds nothing when unused).
- Host tests: 15/15 CTest pass (strict C11/C++17, `-Werror`); coverage preset
  15/15 pass with `--coverage -O0 -g` on the 4 `mdrv_core` sources.
- `quality_gate.py --preset ci --json`: 37/37 steps passed at `9359799`; build,
  symbol, size, host and static checks re-run after `dfa7d85`/`dc16892` and
  passed.
