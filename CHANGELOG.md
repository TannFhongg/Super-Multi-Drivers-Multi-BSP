# Changelog

All notable changes to `mdrv` are documented here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and the project uses
[Semantic Versioning](https://semver.org/). Versions mirror `include/mdrv/version.h`.

## [Unreleased]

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
