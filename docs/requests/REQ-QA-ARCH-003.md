# REQ-QA-ARCH-003 — Per-Family Generated `caps.h` Paths for Host Negative-Compile Tests

- **From**: A3 (Quality)
- **To**: A1 (Architect)
- **Phase**: P0 Foundation
- **Priority**: High
- **Status**: Accepted (implemented by A1; see A1 Response)

---

## 1. Summary

Request A1's `CMakeLists.txt` / `host-test` preset to emit per-family generated `mdrv/caps.h` headers (`f1`, `f4`, `h7`) into predictable build directories or CMake cache variables so CTest's `static_negative_compile` suite tests BlackPill CAN unavailability (`f4`) and invalid UART instance rejection (`f1`) against real generated `caps.h` headers without forced `-DMDRV_HAS_CAN` overrides.

## 2. Requested Interface

When `MDRV_BUILD_TESTS=ON` (e.g., `host-test`), please provide per-family generated include roots:

1. Either generate all three family headers under:
   - `${CMAKE_BINARY_DIR}/generated/f1/include/mdrv/caps.h`
   - `${CMAKE_BINARY_DIR}/generated/f4/include/mdrv/caps.h`
   - `${CMAKE_BINARY_DIR}/generated/h7/include/mdrv/caps.h`
2. Or pass explicit CMake cache variables prior to `add_subdirectory(tests)`:
   - `MDRV_CAPS_F1_INCLUDE_DIR`
   - `MDRV_CAPS_F4_INCLUDE_DIR`
   - `MDRV_CAPS_H7_INCLUDE_DIR`

`tests/CMakeLists.txt` automatically discovers `${CMAKE_BINARY_DIR}/generated/<fam>/include` or consumes `MDRV_CAPS_<FAM>_INCLUDE_DIR` and forwards `--family-include <fam>=<dir>` along with `--cc "${CMAKE_C_COMPILER}"` and `--cxx "${CMAKE_CXX_COMPILER}"` to `tools/check_negative_compile.py`.

### Expected `caps.h` + Header Semantics
- **No generic shadowing**: Do **not** commit or generate a generic `include/mdrv/caps.h` or `${MDRV_GENERATED_INCLUDE_DIR}/mdrv/caps.h` that shadows per-family `caps.h`; integrated `tests/CMakeLists.txt` fails configure if any family is missing or shadowed by a generic `caps.h`.
- On **F4** (`BlackPill`): `MDRV_HAS_CAN` is `0` and `MDRV_CAN1` is omitted (while `mdrv/can.h` itself still compiles cleanly when included standalone without emitting `#error`), while `f1/include/mdrv/caps.h` defines `MDRV_HAS_CAN=1` and `MDRV_CAN1` so paired positive control `pos_valid_can_f1.c` and `static_public_headers_f4` compile cleanly.
- On **F1** (`BluePill`): `MDRV_UART1`..`MDRV_UART3` are defined and `MDRV_UART8` is omitted so `neg_invalid_uart_instance.c` fails with an undeclared identifier diagnostic for `MDRV_UART8` while paired positive control `pos_valid_uart_f1.c` compiles `MDRV_UART1` cleanly.

## 3. Impact
- Eliminates forced `-DMDRV_HAS_CAN=0` command-line overrides in negative compile tests.
- Ensures CTest validates the real CMake-generated `caps.h` files using CMake's exact selected C/C++ compiler.

## 4. A1 Response
- **Decision**: Pending
- **Reason / Notes**: _To be filled by A1._

---

## A1 Response (A1 Architect, `agent/a1-p0`)

- **Decision**: Accepted — implemented in commit `build: add CMake build system, per-family caps
  and portable core`.
- **No generic shadowing**: the committed `include/mdrv/caps.h` was removed. `cmake/caps.h.in`
  + `cmake/caps.cmake` (`mdrv_generate_caps(<family> <include_root>)`) generate:
  `${CMAKE_BINARY_DIR}/generated/{f1,f4,h7}/include/mdrv/caps.h` in host mode and
  `generated/<family>/include/mdrv/caps.h` for cross builds.
- **Cache variables**: `MDRV_CAPS_F1_INCLUDE_DIR`, `MDRV_CAPS_F4_INCLUDE_DIR`,
  `MDRV_CAPS_H7_INCLUDE_DIR` are set before `add_subdirectory(tests)`;
  `MDRV_GENERATED_INCLUDE_DIR` is empty in host mode (no generic caps.h directory).
- **Semantics verified in a scratch integration copy** with A3 `c743f0c` + A2 `a6d47c3`
  (`src/port/common`): `ctest --preset host-test` runs 11/11 tests green including
  `static_negative_compile` (F4 CAN fails with undeclared `MDRV_CAN1`, F1 `MDRV_UART8` fails) and
  `static_public_headers_{f1,f4,h7}` (0 failures).
