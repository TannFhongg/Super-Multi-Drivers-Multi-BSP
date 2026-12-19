# ADR-0012 — Firmware linking of driver IRQ glue and P1 source selection

- **Status:** Accepted
- **Date:** 2026-12-19
- **Phase:** P1

## Context

`boards/<board>/startup.c` defines every interrupt vector as a weak alias of
`Default_Handler` so the P0 skeleton links without drivers. Driver IRQ glue
(`src/port/<family>/irq_*.c`, owned by A2) defines the strong
`<PERIPH>_IRQHandler` symbols and lives in the static `mdrv` archive together
with the portable drivers and family backends.

With GNU ld, a weak definition already satisfies references to a symbol; an
archive member that defines the strong override is only extracted when it
resolves an undefined symbol. Linking `libmdrv.a` normally would therefore
keep the vector table pointing at `Default_Handler` even though the strong
handler exists in the archive. Host tests link the sources directly and do not
reproduce this failure.

Feature options (`MDRV_ENABLE_DMA`, `MDRV_ENABLE_UART`, ...) must also remove
both the driver and its IRQ glue from builds where the peripheral is disabled,
leaving the weak default vector in place.

## Decision

- CMake collects P1 driver sources only when the portable driver file exists:
  - DMA: `src/dma/dma.c`, `src/port/<family>/dma_<family>.c`,
    `src/port/<family>/dma_map_<family>.c`, `src/port/<family>/irq_dma.c`.
  - UART: `src/uart/uart.c`, `src/port/<family>/uart_v1.c` (F1/F4) or
    `uart_v2.c` (H7), `src/port/<family>/irq_uart.c`.
  Once `src/<periph>/<periph>.c` exists, all required family files must exist;
  CMake fails configuration instead of silently omitting an IRQ glue file.
- `mdrv_add_board()` links `mdrv::mdrv` between `-Wl,--whole-archive` and
  `-Wl,--no-whole-archive` so strong IRQ handlers from the archive override the
  weak defaults in `startup.c`. `mdrv` is compiled with
  `-ffunction-sections -fdata-sections` so `--gc-sections` still discards
  unused driver code while keeping every handler referenced by the vector
  table.
- `MDRV_<P>_DEFINE_IRQ_HANDLERS` (derived from `MDRV_ENABLE_IRQ_HANDLERS`,
  default ON) continues to guard the handler definitions inside A2's
  `irq_*.c` files. With `MDRV_ENABLE_IRQ_HANDLERS=OFF`, CMake omits the
  `irq_*.c` files (avoiding an empty translation unit under
  `-Wpedantic -Werror`); with a peripheral disabled, its sources are not
  compiled at all and the weak vector remains.
- `mdrv_board` no longer links `mdrv::mdrv` itself; firmware executables link
  both targets explicitly through `mdrv_add_board()`.
- Examples are added by the root build when no `examples/CMakeLists.txt` is
  present: `dma_mem2mem/main.c` (when `MDRV_ENABLE_DMA`) and `uart_echo/main.c`
  (when `MDRV_ENABLE_UART`) become `mdrv_<board>_<example>` firmware targets.

## Consequences

- Verified on host/ARM toolchain with ELF symbol inspection: enabled peripheral
  handlers appear as strong `T` symbols in the firmware image, not `W`, and the
  vector table entries point at the strong handlers.
- Slightly larger firmware images when drivers are enabled (IRQ handlers kept
  by vector-table references); unused functions are still garbage-collected.
- Future P2/P3 SPI/I2C/CAN backends must follow the same source-list rules and
  keep strong handlers in `irq_*.c`, so they inherit this linking behavior.
- Host test targets are unchanged: they compile driver sources/fakes directly
  and do not use the firmware whole-archive link rule.

## Alternatives considered

- Per-handler `-Wl,-u,<IRQHandler>` options: rejected (must be kept in sync with
  every family vector list; misses new handlers silently).
- Linking all of `mdrv_board` with `--whole-archive`: rejected (would pull
  unrelated board objects and does not fix the driver archive).
- Removing weak aliases from `startup.c`: rejected (breaks skeleton and
  feature-disabled builds without driver sources).
