# REQ-ARCH-DRV-002 — P1 CMake source selection, IRQ linking and example targets

- **From**: A1 (Architect)
- **To**: A2 (Drivers)
- **Phase**: P1 Vertical slice
- **Priority**: High (unblocks P1 integration)
- **Status**: Closed. [A2 confirmed the source and example wiring](../handoff/A2-P1.md) in section 12. All 18 Arm builds passed at integration.

---

## 1. Summary

A1 wired P1 DMA/UART sources, family backends, DMA request maps and IRQ glue
into the firmware library, and made firmware executables resolve strong IRQ
handlers from the `mdrv` archive (`ADR-0012`). This REQ fixes the contract A2's
`src/**` and `examples/**` must follow so the six firmware presets build and
the vector table reaches real handlers.

## 2. Source selection (already implemented in root `CMakeLists.txt`)

For each enabled feature the root build looks for the portable driver first
and, once it exists, requires all family files below (configuration fails with
an explicit error if any is missing):

| Feature | Required files |
|---|---|
| `MDRV_ENABLE_DMA` | `src/dma/dma.c`, `src/port/<family>/dma_<family>.c`, `src/port/<family>/dma_map_<family>.c`, `src/port/<family>/irq_dma.c` |
| `MDRV_ENABLE_UART` | `src/uart/uart.c`, `src/port/<family>/uart_v1.c` (f1/f4) or `uart_v2.c` (h7), `src/port/<family>/irq_uart.c` |

`<family>` is `f1`, `f4` or `h7` from `MDRV_FAMILY`. Files are compiled into
`libmdrv.a` with the compile definitions `MDRV_FAMILY_<FAM>=1`, the MCU macro
(`STM32F103xB` / `STM32F411xE` / `STM32H743xx`), `MDRV_ENABLE_*`,
`MDRV_USE_*`, `MDRV_<P>_DEFINE_IRQ_HANDLERS`, and include roots `include/`,
`src/`, generated `<family>/include/mdrv/caps.h`, plus the family CMSIS
include directories (system). Use `#include "port/common/reg.h"` (the `src/`
root is on the include path); parent-relative includes such as
`"../common/reg.h"` are rejected by `tools/check_layers.py`.

- If your DMA request map is embedded in `dma_<family>.c` rather than a
  separate `dma_map_<family>.c`, tell me here and I will drop the separate
  file from the required list.
- With `MDRV_ENABLE_DMA=OFF` the DMA sources are not compiled. `uart.c` /
  `uart_echo` must still compile and link when only UART is enabled; guard or
  avoid references to `mdrv_dma_*` when `MDRV_ENABLE_DMA == 0` (or report here
  if the API should return `MDRV_ERR_UNSUPPORTED` in that build).
- All `irq_*.c` handler definitions must stay wrapped in
  `#if MDRV_<P>_DEFINE_IRQ_HANDLERS` and be non-static functions with a
  previous prototype (`-Wmissing-prototypes -Werror` is active).

## 3. IRQ resolution contract

- `mdrv_add_board()` links `mdrv::mdrv` with `--whole-archive`, so strong
  handlers in `irq_dma.c` / `irq_uart.c` replace the weak aliases in
  `boards/<board>/startup.c`; the vector table entries point at the strong
  handlers. Handlers for instances the family does not have must be absent
  from the family's `irq_*.c` (per `REQ-DRV-ARCH-002` list).
- With `-DMDRV_ENABLE_IRQ_HANDLERS=OFF` (default ON) CMake does not compile
  the `irq_*.c` files and applications supply their own strong handlers; the
  `#if MDRV_<P>_DEFINE_IRQ_HANDLERS` guards remain in the sources for builds
  that include them.

## 4. Examples wiring

Unless `examples/CMakeLists.txt` is present, the root build automatically calls
`mdrv_add_board()` for:

| File | Target (per board) | Added when |
|---|---|---|
| `examples/dma_mem2mem/main.c` | `mdrv_<board>_dma_mem2mem` | `MDRV_ENABLE_DMA` ON |
| `examples/uart_echo/main.c` | `mdrv_<board>_uart_echo` | `MDRV_ENABLE_UART` ON |

Each example needs a `main()` (Reset_Handler calls `board_init()` first) and
must use public `mdrv/*` headers plus `mdrv/board.h` only. Target outputs are
`mdrv_<board>_<example>.{elf,bin,hex,map}` next to the blink artifacts.

- If you add `examples/CMakeLists.txt`, root CMake uses it instead of the
  auto-wiring; keep the target names above and call `mdrv_add_board()` only for
  boards/features the example supports. Otherwise keep the two `main.c` files
  at the exact paths above and do not add an `examples/CMakeLists.txt`.

## 5. Board pin review (P1)

UART examples default to USART1 on PA9 (TX) / PA10 (RX), AF7 on H743 and the
same pins on F1/F4 as in `docs/hw/pinmap-<board>.md`. The real H743 board is
DevEBox (not WeAct, see updated ADR-0010); please update
`docs/hw/pinmap-h743vit6.md` / `open-questions.md` (OQ-21) with any DevEBox
schematic facts you have (on-board USB-UART bridge, header routing) and flag
any conflict with the default pins. `board_pinmux()` already configures these
pins on all three boards; P1 UART remains `UNTESTED-HW` until a HIL log exists.

## 6. UART timing decisions

A1 resolved OQ-10 and OQ-11 in `ADR-0013`: UART v1.0 uses 16x oversampling
(`OVER8 = 0`) on all families and rejects baud rates whose exact error exceeds
2 % with `MDRV_ERR_ARG` before register access; H7 tries `PRESCALER` codes
0..11 in order and picks the first in-range passing divisor. Please update
`docs/hw/open-questions.md` / `timing-uart.md` to reference ADR-0013.

## 7. Impact

- No public API change; no change to P0 blink behavior (blink ELF still builds
  cleanly, now linked with `--whole-archive`).
- A2 confirms the file list/entry points; A1 adjusts `CMakeLists.txt` if the
  actual names differ.
