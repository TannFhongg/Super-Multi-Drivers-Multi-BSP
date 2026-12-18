# third_party — vendored CMSIS headers

Owned by A1 (Architect). Only register/bitmask/IRQn definitions and CMSIS-Core
intrinsics are vendored here. No HAL, LL, StdPeriph or CubeMX code is present.

| Directory | Source repository | Pinned commit | Version | License |
|---|---|---|---|---|
| `cmsis_core/` | https://github.com/STMicroelectronics/cmsis_core | `1f0cb46299afcb71934d25ce1763915d407c2a5b` | CMSIS-Core(M) 6.4.0 | Apache-2.0 (`cmsis_core/LICENSE.md`) |
| `cmsis_device_f1/` | https://github.com/STMicroelectronics/cmsis_device_f1 | `c8e9a4a4f16b6d2cb2a2083cbe5161025280fb22` | STM32F1 CMSIS device (see `stm32f103xb.h`) | Apache-2.0 (`cmsis_device_f1/LICENSE.md`) |
| `cmsis_device_f4/` | https://github.com/STMicroelectronics/cmsis_device_f4 | `8c79dcf2f1d866d139a5d66240083ae6194b6dd1` | STM32F4 CMSIS device (see `stm32f411xe.h`) | Apache-2.0 (`cmsis_device_f4/LICENSE.md`) |
| `cmsis_device_h7/` | https://github.com/STMicroelectronics/cmsis_device_h7 | `693f8f0a37e7396b234e177f7570b818de0f45bd` | STM32H7 CMSIS device (see `stm32h743xx.h`) | Apache-2.0 (`cmsis_device_h7/LICENSE.md`) |

## Files kept

Only the headers needed by the three target parts are kept (the upstream repositories
contain every part of the family):

- `cmsis_core/Include/`: `core_cm3.h`, `core_cm4.h`, `core_cm7.h`, `cmsis_*.h`,
  `cmsis_version.h`, `m-profile/*.h` (Cortex-A/R profile headers removed).
- `cmsis_device_f1/Include/`: `stm32f1xx.h`, `stm32f103xb.h`, `system_stm32f1xx.h`.
- `cmsis_device_f4/Include/`: `stm32f4xx.h`, `stm32f411xe.h`, `system_stm32f4xx.h`.
- `cmsis_device_h7/Include/`: `stm32h7xx.h`, `stm32h743xx.h`, `system_stm32h7xx.h`.

`SystemInit()` / `SystemCoreClockUpdate()` are not compiled from vendor `Source/` files:
the BSP owns the clock tree in `boards/<board>/board.c`. A minimal `SystemCoreClock`
definition lives in each board's `board.c`.

## Updating

1. Check out the new upstream commit in a scratch directory outside the repo.
2. Copy only the files listed above plus `LICENSE.md`.
3. Update the commit hash and version columns in this table in the same commit.
