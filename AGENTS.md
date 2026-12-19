# AGENTS.md — working rules for coding agents in `mdrv`

This is the executable summary of `00_SHARED_CONTEXT.md` and `05_PROJECT_RULES.md`.
If anything here conflicts with `00_SHARED_CONTEXT.md`, that file wins (then
Accepted ADRs, then `01/02/03_AGENT_*.md`).

## Project in one paragraph

`mdrv` is a bare-metal, register-level driver library (I2C, SPI, UART, DMA, CAN)
for three STM32 boards: BluePill (STM32F103C8T6, Cortex-M3), BlackPill
(STM32F411CEU6, Cortex-M4F, no CAN), H743VIT6 (STM32H743VIT6, Cortex-M7). Only
CMSIS-Core + CMSIS-Device headers (vendored in `third_party/`) are used. No HAL,
LL, StdPeriph or CubeMX code. One public API in `include/mdrv/`, bound at build
time to family/IP backends; no vtable in production; C11 (`-std=c11`) with C++17
header compatibility.

## Ownership (do not edit outside your area; file a REQ instead)

| Area | Owner |
|---|---|
| `include/`, `src/core/`, `boards/`, `third_party/`, `CMakeLists.txt`, `CMakePresets.json`, `cmake/{toolchain,boards,caps}*`, `docs/adr`, `docs/design`, `AGENTS.md`, `CODEOWNERS` | A1 Architect |
| `src/{i2c,spi,uart,dma,can}/`, `src/port/**` (incl. `src/port/common/`), `examples/`, `docs/hw/`, `tests/unit/drivers/**` | A2 Drivers |
| `tests/` (support, mocks, models, static, fuzz, hil, unit/core, unit/tools), `tools/`, `ci/`, `.github/`, lint/format configs, `cmake/{warnings,sanitizers,coverage}.cmake`, `docs/quality/` | A3 Quality |

- Cross-area change: create `docs/requests/REQ-<FROM>-<TO>-NNN.md` (reason,
  requested change, impact, priority). The owner answers in the same file with
  `Status: Accepted | Rejected + reason`.
- Never edit another agent's files to make CI green.

## Hard rules

- No invented registers/bits/addresses/errata. Registers come from CMSIS device
  headers; behaviour from the reference manual with a section citation
  (`/* RM0008 §7.3.2 ... */`); errata from the errata sheet of the exact part.
- Forbidden in `include/`, `src/`, `boards/`: `malloc/free`, VLA, recursion,
  `stdio`/`printf`, `float`/`double`, `setjmp/longjmp`, `str*` functions (only
  `mem*`), hidden mutable `static` state, C bitfield/struct register overlays,
  dropping `volatile`, `#ifdef BOARD_*` in `src/` (use family/IP/caps macros).
- Every hardware wait is bounded by `timeout_ms`; on timeout return
  `MDRV_ERR_TIMEOUT` and leave hardware safe.
- No hardcoded clock frequencies; ask `board_periph_clock_hz()`.
- Code, comments, commits and docs in the repo are English. User reports are
  Vietnamese, ≤ 25 lines.
- Hardware is never claimed as tested without a HIL log: default `UNTESTED-HW`.
- Commits: small, Conventional Commits (`feat(scope): ...`, `fix`, `docs`,
  `test`, `build`, `refactor`, `chore`), one concern per commit, each buildable.
  Do not push unless asked.
- No `TODO/FIXME` without an `ADR-xxxx` or `ISSUE-nnn` reference.
- Suppressions: `NOLINT(check): reason — ADR-XXXX/ISSUE-NNN` only; no
  file-level disables, no global `-Wno-*`, no `-w`.

## Repository map

```
include/mdrv/        public API (status, types, compiler, version, board, dma, uart, spi, i2c, can)
                     mdrv/caps.h is GENERATED per family under build/<preset>/generated/<fam>/include
src/core/            ringbuf, timeout, crit hooks, status_str, libc_min (freestanding mem*)
src/<periph>/        portable driver logic (A2, P1+)
src/port/common/     reg.h, rcc_periph.h, nvic.h, cache.h, mdrv_cmsis.h (A2)
src/port/<family>/   register backends and IRQ glue (A2, P1+)
boards/<board>/      startup.c, board.c, board_config.h, <board>.ld, main.c, openocd.cfg
third_party/         pinned CMSIS-Core + CMSIS-Device headers (see third_party/README.md)
cmake/               toolchain, boards, caps generator; warnings/sanitizers/coverage (A3)
tests/               host test suite (A3), driver unit tests (A2)
docs/                adr/, design/, requests/, handoff/, hw/ (A2), quality/ (A3)
```

## Build, test and quality commands

Pinned tool versions: `ci/toolchain-versions.env`. Local check:
`python tools/check_tool_versions.py`.

### Cross firmware (3 boards × Debug/Release)

```bash
cmake --preset bluepill-debug    && cmake --build --preset bluepill-debug
cmake --preset bluepill-release  && cmake --build --preset bluepill-release
cmake --preset blackpill-debug   && cmake --build --preset blackpill-debug
cmake --preset blackpill-release && cmake --build --preset blackpill-release
cmake --preset h743-debug        && cmake --build --preset h743-debug
cmake --preset h743-release      && cmake --build --preset h743-release
```

Artifacts: `build/<preset>/mdrv_<board>_blink.{elf,bin,hex,map}`. BluePill
clone with 128 KB flash: `-DMDRV_FLASH_KB=128` (or `-Wl,--defsym=__flash_kb=128`).
BlackPill prints `MDRV_ENABLE_CAN forced OFF ...` at configure time.

### Host tests

```bash
cmake --preset host-test          && cmake --build --preset host-test
ctest --preset host-test --output-on-failure
cmake --preset host-test-asan     && cmake --build --preset host-test-asan
ctest --preset host-test-asan --output-on-failure
cmake --preset host-test-coverage && cmake --build --preset host-test-coverage
ctest --preset host-test-coverage --output-on-failure
```

On Windows, if the default `cc` is not runnable, pass
`-DCMAKE_C_COMPILER=<gcc.exe> -DCMAKE_CXX_COMPILER=<g++.exe>` or set `CC`/`CXX`.

### Quality gates and static checks

```bash
python tools/quality_gate.py --list
python tools/quality_gate.py --fast
python tools/quality_gate.py --preset ci
python tools/check_layers.py
python tools/check_forbidden.py
python tools/check_suppressions.py
python tools/check_headers.py --include-dir include \
  -I build/host-test/generated/f1/include -D MDRV_FAMILY_F1=1
python tools/check_negative_compile.py --family-include f1=build/host-test/generated/f1/include \
  --family-include f4=build/host-test/generated/f4/include \
  --family-include h7=build/host-test/generated/h7/include
python tools/check_complexity.py
python tools/check_analyzed_files.py \
  --compile-db build/bluepill-debug/compile_commands.json \
  --compile-db build/blackpill-debug/compile_commands.json \
  --compile-db build/h743-debug/compile_commands.json
python tools/check_symbols.py --nm arm-none-eabi-nm --family f1 build/bluepill-release/libmdrv.a
python tools/size_report.py --build-dir build/bluepill-release
```

The host build does not compile `boards/*.c`; pass the three cross compile DBs
to `check_analyzed_files.py` so board sources are covered too.

## Architecture layering (enforced by `tools/check_layers.py`)

```
examples ──► include/mdrv/*.h  (public: only stdint/stddef/stdbool + mdrv/*)
src/<periph>/ ──► include/mdrv, src/core/*.h, own <periph>_port.h
src/port/<fam>/ ──► CMSIS device header of that family + src/port/common
boards/<b>/ ──► include/mdrv/board.h + src/port/common + CMSIS of that family
```

## P0 decisions to read before changing behaviour

- ADR-0003: error precedence, `timeout_ms == 0` (single check, no background
  transfer), buffer lifetime, abort/deinit callback context, CAN events.
- ADR-0004: DMA buffer rule (`board_dma_addr_ok`), `.dma_buffer`, cache policy.
- ADR-0006: `mdrv_crit_lock/unlock`, `mdrv_tick_now_ms` hooks (boards provide
  strong definitions; host tests override in `tests/support/mdrv_test.c`).
- ADR-0007: generated per-family `mdrv/caps.h` (no generic header).
- ADR-0010: board identity assumptions (HSE crystals, LEDs, DevEBox H743 board).
- ADR-0012: firmware linking (whole-archive `mdrv` for strong IRQ handlers).
- ADR-0013: UART v1.0 OVER16-only and exact 2 % baud error contract.
- ADR-0014: GNU libgcc compiler runtime linked last in firmware (no newlib).
- ADR-0015: BSP-owned IRQ owner bindings (`src/core/irq_bindings.h` +
  `boards/common/irq_bindings.c`) and shared `src/core/dma_transfer.h`.
- ADR-0011: H743 kernel clock selections.
