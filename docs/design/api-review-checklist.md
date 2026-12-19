# API review checklist — `mdrv` public headers

Run for every change to `include/mdrv/**`. One row per principle per
peripheral; mark `PASS` / `N/A` (with reason) / `FAIL` (blocks freeze).

- **Review date**: 2026-12-19 (P0 acceptance review, A1 Architect)
- **Reviewed files**: `include/mdrv/{compiler,status,types,version,board,dma,uart,spi,i2c,can}.h`,
  `cmake/caps.h.in`, `cmake/caps.cmake`, `CHANGELOG.md`, `docs/design/api-guidelines.md`,
  `docs/adr/ADR-0001..0011`

## A. Per-principle matrix (5 peripherals × 11 principles)

| # | Principle | DMA | UART | SPI | I2C | CAN |
|---|---|---|---|---|---|---|
| 1 | Easy to use correctly (ids, enums, const, NODISCARD) | PASS (`dma.h`, `mdrv_dma_ctrl_t`) | PASS (`uart.h`, `mdrv_uart_id_t`) | PASS (`spi.h`, `mdrv_spi_id_t`) | PASS (`i2c.h`, `mdrv_i2c_id_t`) | PASS (`can.h`, `mdrv_can_id_t`) |
| 2 | Same pattern and parameter order `(handle, dev?, buf, len, timeout_ms)` | PASS (`init/deinit/start/wait/abort/is_busy`) | PASS (`init/deinit/write/read/*_async/abort/is_busy`) | PASS (`bus_init/bus_deinit/transfer/_async/abort/is_busy`) | PASS (`bus_init/bus_deinit/write/read/write_read/*_async/abort/is_busy`) | PASS (`init/deinit/send/receive/recover/get_error_state`) |
| 3 | Caller-owned handle `priv[N]`, no malloc, size documented | PASS (`priv[24]` = 96 B, ADR-0001) | PASS (`priv[48]` = 192 B, ADR-0001) | PASS (`priv[40]` = 160 B, ADR-0001) | PASS (`priv[48]` = 192 B, ADR-0001) | PASS (`priv[56]` = 224 B, ADR-0001) |
| 4 | `const` config + `MDRV_<P>_CONFIG_DEFAULT`, copied at init | PASS (C11+C++17 verified) | PASS (C11+C++17 verified) | PASS (bus+dev C11+C++17 verified) | PASS (bus+dev C11+C++17 verified) | PASS (C11+C++17 verified) |
| 5 | Returns `mdrv_status_t`, validates args first, documented precedence | PASS (`dma.h:96-98` + `status.h`) | PASS (`uart.h:13,80` + `status.h`) | PASS (`spi.h:101` + `status.h`) | PASS (`i2c.h:74` + `status.h`) | PASS (`can.h:87` + `status.h`) |
| 6 | `MDRV_XFER_*` in config; DMA bound by `mdrv_dma_t *` | N/A (DMA is the bound engine itself) | PASS (`tx_mode`, `rx_mode`, `tx_dma`, `rx_dma`) | PASS (`mode_xfer`, `tx_dma`, `rx_dma`) | PASS (`mode`, `tx_dma`, `rx_dma`) | N/A (hardware TX mailboxes / RX FIFOs / Message RAM) |
| 7 | Callback ISR-context documented; ISR-safe/task-safe labels | PASS (`dma.h` cb + 9 fns `@note`) | PASS (`uart.h` cb + 10 fns `@note`) | PASS (`spi.h` cb + `cs` + 6 fns `@note`) | PASS (`i2c.h` cb + 10 fns `@note`) | PASS (`can.h` cb + 6 fns `@note`) |
| 8 | Buffer ownership + DMA buffer constraints (`MDRV_ERR_ARG`) | PASS (`MDRV_DMA_BUFFER`, `buf_check`, `cache_*`) | PASS (borrowed async + blocking contract) | PASS (borrowed async + blocking contract) | PASS (borrowed async + blocking contract) | N/A (frames copied by value; no DMA buffer) |
| 9 | Unsupported feature → `MDRV_ERR_UNSUPPORTED`; caps compile-time ids | PASS (`caps.h`, `MDRV_DMA_MAX_CONTROLLERS`) | PASS (`caps.h`, `neg_invalid_uart_instance.c`) | PASS (`caps.h`, 8/16-bit & POLL async rules) | PASS (`caps.h`, Fm+ & POLL async rules) | PASS (`neg_blackpill_can_unavailable.c`, FD unsupported) |
| 10 | Version macros, CHANGELOG entry, `MDRV_DEPRECATED` policy | PASS (`version.h` 0.1.0, `compiler.h`, `CHANGELOG.md`) | PASS | PASS | PASS | PASS |
| 11 | Bus/device split (SPI, I2C); N/A for DMA/UART/CAN | N/A (single-channel DMA handle) | N/A (point-to-point peripheral) | PASS (`mdrv_spi_bus_t` / `mdrv_spi_device_t`, ADR-0005) | PASS (`mdrv_i2c_bus_t` / `mdrv_i2c_device_t`, ADR-0005) | N/A (shared broadcast bus; id/filters in frame/cfg) |

### Principle review evidence and fixes applied

1. **Principle 1**: All 5 peripherals use distinct generated id enums (`mdrv_{dma_ctrl,uart_id,spi_id,i2c_id,can_id}_t` in `cmake/caps.h.in`; on F4 `mdrv_can_id_t` has no enumerators so `MDRV_CAN1` fails compile). `channel`/`request` in `mdrv_dma_config_t` are `uint8_t` because hardware encoding differs across F1/F4/H7 (`dma.h:65-68`). Every read-only pointer is `const` and every `mdrv_status_t`-returning API has `MDRV_NODISCARD` (`dma.h` 6/6, `uart.h` 8/8, `spi.h` 5/5, `i2c.h` 9/9, `can.h` 6/6).
2. **Principle 2**: Consistent `(handle, [dev], buf, len, timeout_ms)` parameter ordering across blocking/async calls and identical callback signature `(handle*, mdrv_xfer_event_t, mdrv_status_t, void *)`. SPI uses `mode_xfer` (distinct from CPOL/CPHA `mode`); UART uses `tx_mode`/`rx_mode` (independent directions).
3. **Principle 3**: Handles are caller-owned `mdrv_priv_word_t priv[N]` (`compiler.h:90`, ADR-0001). Port-level `_Static_assert(sizeof(port_state) <= sizeof(priv))` checks will be enforced in P1–P3 when `src/port/<family>/` drivers land.
4. **Principle 4**: Initial P0 review caught C++17 `-Wpedantic -Werror` rejection of designated initializers in all 7 `MDRV_*_DEFAULT` macros. Fixed in `include/mdrv/{dma,uart,spi,i2c,can}.h` using `#ifdef __cplusplus` positional aggregate initializers (with `nullptr`) and C11 designated initializers in `#else`. Verified across F1/F4/H7 in both C11 and C++17 (local + `static const` / `constexpr` instantiation).
5. **Principle 5**: `status.h:20-31` fixes error precedence `ARG → STATE → BUSY → UNSUPPORTED → TIMEOUT → HW → ABORTED`. Fixed Doxygen omission in `dma.h:97-98` (`MDRV_ERR_STATE` on double `mdrv_dma_init`). Runtime enforcement pending P1–P3 drivers.
6. **Principle 6–8**: Fixed Doxygen omissions in `dma.h` (`mdrv_dma_deinit` active-transfer `ABORTED` + task-ctx note, `mdrv_dma_abort` task-ctx/IRQ-masked note, `mdrv_dma_start` no-restart-in-callback note) and corrected ADR reference `(ADR-0007)` → `(ADR-0005)` in `spi.h:3` and `i2c.h:3`, plus `board.h:109` (`empty inline` → `no-op`).
7. **Principle 9–11**: Verified against `cmake/caps.cmake`, `tests/static/negative/`, `include/mdrv/version.h` (`0.1.0`), `include/mdrv/compiler.h` (`MDRV_DEPRECATED`), and `CHANGELOG.md`.

## B. Semantic contract checks (ADR-0003)

> Note: In P0, semantic contracts are verified at the **header/Doxygen & ADR-0003 specification level**.
> Runtime behavioral verification requires the P1–P3 driver implementations (`src/{dma,uart,spi,i2c,can}/`).

- [x] **Header/Doc** *(runtime untested in P0)*: `timeout_ms == 0` documented as one non-blocking check; hardware stopped on return (`types.h:54-63,74-82`, `uart.h:7,107-108`, `spi.h:125-126`, `i2c.h:96-97,116-117,145`, `can.h:112,126`; `mdrv_dma_wait` polls an active async DMA started by `mdrv_dma_start`).
- [x] **Header/Doc** *(runtime untested in P0)*: `MDRV_TIMEOUT_FOREVER` documented as explicit opt-in, never in ISR (`types.h:65-71`).
- [x] **Header/Doc** *(runtime untested in P0)*: Zero-length transfer: `MDRV_OK`, no hardware access, no callback for `uart/spi/i2c` in all modes (`uart.h:8,112,135,149,162`, `spi.h:132,152`, `i2c.h:102,122,137,162,178`, `REQ-DRV-ARCH-001` §2.6); raw `mdrv_dma_start` requires `count > 0` and returns `MDRV_ERR_ARG` for `0` (`dma.h:124-125`).
- [x] **Header/Doc** *(runtime untested in P0)*: Async start while busy / blocking while busy → `MDRV_ERR_BUSY` (`dma.h:126`, `uart.h:115,137,150,163`, `spi.h:134,153`, `i2c.h:104,124,147,163,179`).
- [x] **Header/Doc** *(runtime untested in P0)*: `abort` idle → `MDRV_OK`, no callback; `abort` active → `ABORTED` once, task context, IRQ masked (`dma.h:143-153`, `uart.h:170-185`, `spi.h:163-173`, `i2c.h:188-198`).
- [x] **Header/Doc** *(runtime untested in P0)*: `deinit` active → abort + `ABORTED` once before return; idempotent (`dma.h:103-111`, `uart.h:89-98`, `spi.h:110-116`, `i2c.h:83-89`; CAN has no abort/async transfers).
- [x] **Header/Doc** *(runtime untested in P0)*: `init` twice → `MDRV_ERR_STATE` (`dma.h:97-98`, `uart.h:81`, `spi.h:102`, `i2c.h:75`, `can.h:88`).
- [x] **Header/Doc** *(runtime untested in P0)*: Callback exactly once; no START event; not re-entrant from callback (`types.h:44-46`, `dma.h:127-128`, `uart.h:10,152-153`, `spi.h:155-156`, `i2c.h:165-166`).
- [x] **Header/Doc** *(runtime untested in P0)*: `cb == NULL` allowed / events dropped (`ADR-0003` §9, `api-guidelines.md` §96, `cb` fields in all 5 headers).
- [x] **Header/Doc** *(runtime untested in P0)*: Handle idle and reusable after any error/timeout; hardware left safe (`types.h:77-79`, `uart.h:105-106,131`, `spi.h:123-124`, `i2c.h:95-96,115`, `ADR-0003` §10).
- [x] **Header/Doc** *(runtime untested in P0)*: Clock infeasibility → `MDRV_ERR_ARG` before hardware enable (`uart.h:80-81`, `spi.h:101`, `i2c.h:74`, `can.h:87`).
- [x] **Header/Doc** *(runtime untested in P0)*: DMA buffer invalid → `MDRV_ERR_ARG` before DMA start (`dma.h:122,125,176`, `board.h:116-130`, `ADR-0004`).
- [x] **Header/Doc** *(runtime untested in P0)*: CAN: bus-off → `MDRV_ERR_BUS`; callback events; filter limit `MDRV_CAN_MAX_FILTERS` (`can.h:38-41,69,107-109,115`, `caps.h.in:60`).

## C. Header hygiene (automated by `tools/check_headers.py`)

- [x] Only `<stdint.h>`, `<stddef.h>`, `<stdbool.h>` and `mdrv/*` included (`tools/check_layers.py` = 0 violations).
- [x] Self-contained C11 and C++17 (`-std=c11`/`-std=c++17 -Wall -Wextra -Wpedantic -pedantic-errors -Werror` + strict conversion/shadow flags), double include idempotent, no CMSIS symbols (`static_public_headers_{f1,f4,h7}` PASS via GCC 16.1.0; plus scratch C11+C++17 probes instantiating all 7 `MDRV_*_DEFAULT` macros across F1/F4/H7 PASS).
- [x] Every public function/type has Doxygen; every function has `@note` ISR/task-safety label.
- [x] Negative compile tests cover absent instances (`MDRV_UART8` on F1) and CAN on F4 (`MDRV_CAN1` on F4) (`static_negative_compile`: 5/5 PASS).
- [x] No `#ifdef BOARD_*` or family-specific register detail in the API (`tools/check_layers.py` = 0 violations).

## D. API v0.1 freeze status and remaining gaps

- **Freeze status**: The P0 integration coordinator froze the v0.1.0 public headers and documented contracts at `c0f48b9` on 2026-12-19. ADR-0008 defines the CAN scope. Runtime conformance remains a separate check for each driver when implemented.
- **Verified in P0**:
  - Public API headers (`include/mdrv/*.h`) and generated per-family `mdrv/caps.h` compile cleanly standalone and combined under strict C11 and C++17 for F1, F4, and H7 (`static_public_headers_{f1,f4,h7}`, `static_negative_compile`).
  - All 7 `MDRV_*_DEFAULT` macros instantiate cleanly in strict C11 and C++17 across F1/F4/H7 (verified in external scratch probes).
  - Layering, forbidden-construct, suppression, complexity, docs-links, and cross-compile symbol checks pass with 0 violations.
- **Remaining gaps (honest accounting)**:
  1. **Board assumptions**: ADR-0010 was revised/accepted in P1 to record the
     real H743 board as DevEBox (keeping the P0 clock/LED configuration);
     DevEBox schematic verification (HSE, LED, USART1 routing) remains open
     with A2 OQ-21.
  2. **UART timing clarification (P1)**: ADR-0013 settles 16x oversampling and
     the exact <= 2 % baud error rule; `uart.h` Doxygen updated without a
     signature/ABI change. Runtime conformance still needs A2's P1 driver tests.
  3. **P1 cross-review of A2 `64d5e81` + A3 `d0712ef` (corrected evidence,
     2026-12-19)**: headers were NOT changed in signature/ABI by A2/A3
     (`include/mdrv/**` diff empty). A1 clarified Doxygen only: `dma.h`/
     `uart.h`/`types.h` (bounded EN=0 wait, shared controller clock ownership,
     abort keeps claim/clock, deinit releases only after hardware quiesced,
     stop-timeout: no ABORTED yet and buffer stays borrowed until a bounded
     retry observes EN=0 then delivers ABORTED exactly once, rejected starts
     leave in-flight transfer untouched). Fresh overlay (`c18ff53`+`64d5e81`+
     `d0712ef` only): **45/48 CTest** (3 fails: `test_port_backend_{f1,f4,h7}`
     — parity M bits, UART init NVIC enable, DMDIS direct mode), portable P1
     95.5 % line (997/1044) / 80.69 % branch (468/580), port 86.97 % line
     (1148/1320) / 87.69 % branch (620/707), baud math 100 % branch, 6/6
     presets, ABI defaults C11+C++17 pass, `_Static_assert` handle sizes pass.
     An earlier 45/45 run omitted the backend targets and quoted port 100 %
     from a smaller coverage set; those figures are superseded. Runtime
     review found open defects (coordinator scenarios 1-8, QA REQ-QA-DRV-003,
     A1 REQ-ARCH-DRV-003) — see `docs/design/refactor-1.md` §3a; P1 is **not
     accepted** until A2 fixes and re-review passes.
  4. **Automated A3 checks now cover `*_DEFAULT` and ABI layout**: A3 added
     `tests/static/abi/abi_defaults_check.{c,cpp}` (6 CTest entries for
     F1/F4/H7 × C11/C++17); `check_headers.py` still only includes headers
     without macro instantiation (covered by the ABI tests).
  5. **Tools/platforms absent in local run**: Clang / `clang-tidy` /
     `cppcheck` / `doxygen` / `gcovr`; local coverage is collected via
     `tools/collect_gcov.py` (gcov JSON, local GCC 16.1.0). Docker / remote
     GitHub CI and hardware HIL (`UNTESTED-HW`) were not run.
  6. **Refactor #1 final re-review (2026-12-20, snapshot `review-queue12`)**:
     supersedes the P1 NOT-accepted status in item 3 above (historical
     `64d5e81`/`d0712ef` evidence preserved). Public v0.1.0 header signatures
     and ABI remain unchanged; `hostres.log` passes **57/57** (including
     `static_public_headers_{f1,f4,h7}`, `static_abi_defaults_{f1,f4,h7}_{c11,cpp17}`,
     `static_negative_compile`, `test_port_backend_{f1,f4,h7}`,
     `test_driver_backend_{dma,uart}_{f1,f4,h7}`,
     `test_driver_dma_deferred_{f1,f4,h7}` 8/8 × 3, and
     `test_driver_{dma,uart}_core_{f1,f4,h7}`). Private contracts added by A1
     are aligned: `mdrv_dma_check_uart_route()` (`src/core/dma_transfer.h`,
     `25faa42`) is implemented in `src/dma/dma.c` and called from
     `src/uart/uart.c`, and `mdrv_dma_deferred_tick()` (`src/core/irq_bindings.h`,
     `287543f`) matches `src/dma/dma_port.h` and `dma_deferred_tick_impl()`.
     DMA and UART runtime contracts are now host/shadow-register verified
     (SPI/I2C/CAN remain P2–P3 runtime-untested); **Refactor #1 PASS (closed)**
     per `docs/design/refactor-1.md` §8. Coordinator also verified 18/18
     `-DMDRV_WERROR=ON` Arm builds on `review-queue12`, ELF `nm` strong
     default DMA/UART vectors vs weak IRQ-off vectors with
     `mdrv_dma_deferred_tick()` linked when DMA is on and absent when off, and
     all 338 tracked files matching reviewed sources. Non-API remaining items:
     DevEBox OQ-21 / `UNTESTED-HW`, coordinator final P1 merge sign-off,
     `ci/coverage-baseline.json` re-baseline, and CI/Linux sanitizer/lint
     gates.
