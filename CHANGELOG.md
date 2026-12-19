# Changelog

All notable changes to `mdrv` are documented here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and the project uses
[Semantic Versioning](https://semver.org/). Versions mirror `include/mdrv/version.h`.

## [Unreleased]

### Added — P1 Vertical slice (0.1.0, driver code UNTESTED-HW)

- Firmware build wiring for P1 DMA and UART drivers: conditional selection of
  portable logic, per-family backends, DMA request maps and IRQ glue per
  `MDRV_ENABLE_*`; automatic `mdrv_<board>_dma_mem2mem` and
  `mdrv_<board>_uart_echo` example targets when their `main.c` files exist.
- Firmware executables link `mdrv` as a whole archive so strong IRQ handlers
  override the weak startup aliases; `MDRV_ENABLE_IRQ_HANDLERS=OFF` omits IRQ
  glue and leaves user handlers in control (ADR-0012).
- H743 `board_pinmux` adds LQFP100 default pins for UART4/UART5/UART8 so every
  H743 UART instance in `caps.h` has a pin table entry.
- Board identity ADR-0010 revised: the real H743VIT6 board is DevEBox; P0
  clock/LED configuration is kept unchanged.
- UART v1.0 baud contract settled (ADR-0013): 16× oversampling, exact <= 2 %
  baud error check, deterministic H7 prescaler selection; `mdrv_uart_init`
  Doxygen clarifies the rule without an API signature change.
- Firmware executables link GNU libgcc last (after `mdrv`/`mdrv_core`, outside
  `--whole-archive`) while keeping `-nostdlib` and no newlib, so compiler
  runtime helpers such as `__aeabi_uldivmod` resolve on all three families
  (ADR-0014).
- Host `mdrv_core` links the `mdrv_coverage` and `mdrv_sanitizers` interface
  targets when present so `src/core` objects receive instrumentation flags
  (REQ-QA-ARCH-004).
- Private driver support headers and BSP-owned IRQ bindings (ADR-0015, response
  to REQ-DRV-ARCH-003): `src/core/irq_bindings.h` declares
  `mdrv_dma_owners[2][8]` / `mdrv_uart_owners[8]`, zero-initialised storage
  lives in `boards/common/irq_bindings.c` and is linked once into each firmware
  executable (`mdrv_add_board`, per-array sections, discarded when unused);
  `src/core/dma_transfer.h` shares `mdrv_dma_transfer_t` and
  `mdrv_dma_start_with_cb()` between `src/dma/` and `src/uart/`. Public v0.1
  API unchanged.
- `docs/design/refactor-1.md` (Refactor #1 snapshot; final cross-review of A2/A3
  P1 code deferred until those commits land).

### Added — P0 Foundation (0.1.0)

- Repo skeleton, CMake ≥ 3.25 + Ninja build with presets `bluepill-{debug,release}`,
  `blackpill-{debug,release}`, `h743-{debug,release}`, `host-test`,
  `host-test-asan`, `host-test-coverage`, `ci`; `mdrv_add_board()`;
  `MDRV_ENABLE_{I2C,SPI,UART,DMA,CAN}` options (CAN forced off on BlackPill).
- Vendored pinned CMSIS-Core 6.4.0 and CMSIS-Device headers for STM32F103xB,
  STM32F411xE, STM32H743xx (Apache-2.0).
- Public API v0.1 (`include/mdrv/`): `status`, `types`, `compiler`, `version`,
  `board`, `dma`, `uart`, `spi`, `i2c`, `can`; `caps.h` generated per family.
- Portable core (`src/core/`): ring buffer, wrap-safe timeout helpers, critical
  section/tick weak hooks, `mdrv_status_str`, freestanding `mem*` helpers.
- Board support (`boards/`): startup/vector table, linker scripts, verified clock
  trees, SysTick, LED blink skeleton, pinmux, DMA address check, I2C recovery,
  OpenOCD configs for BluePill, BlackPill, H743VIT6.
- Design docs: API guidelines, API review checklist, clock-tree documents;
  ADR-0001…ADR-0011.
- `AGENTS.md`, `CODEOWNERS`, `CHANGELOG.md`.

### Notes

- All board code is `UNTESTED-HW`; firmware builds clean with 0 warnings.
- The P0 review froze the public API v0.1.0 with classic CAN on F1 and H7
  and CAN disabled on F411 (ADR-0008). ADR-0010 remains proposed pending
  confirmation of the physical boards, HSE and LEDs.
