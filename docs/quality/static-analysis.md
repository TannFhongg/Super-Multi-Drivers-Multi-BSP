# Static Analysis, Compiler Warnings, and Suppression Policy (`mdrv`)

Owned by Agent 3 (Quality). Implements `03_AGENT_QUALITY.md` §3.2 and §4.

## 1. Compiler Warning Matrix (`cmake/warnings.cmake`)

`mdrv_warnings` (`INTERFACE`, alias `mdrv::warnings`) probes every flag with `-Werror` enabled
during configure (`_mdrv_add_c_warning_if_supported` / `_mdrv_add_cxx_warning_if_supported`) so
unsupported compiler flags never fail or silently pass with warnings.

### C11 Flags (`$<$<COMPILE_LANGUAGE:C>:...>`)
- Base flags: `-Wall -Wextra -Wpedantic -Werror=implicit-function-declaration
  -Werror=incompatible-pointer-types -Werror=int-conversion -Wshadow -Wconversion
  -Wsign-conversion -Wcast-qual -Wcast-align -Wstrict-prototypes -Wmissing-prototypes
  -Wmissing-declarations -Wundef -Wpointer-arith -Wvla -Wfloat-equal -Wdouble-promotion
  -Wformat=2 -Wswitch-enum -Wnull-dereference -Wwrite-strings -Wshift-overflow=2
  -Wstrict-aliasing=2`
- GCC-only flags (when supported): `-Wduplicated-cond -Wduplicated-branches -Wlogical-op
  -Wjump-misses-init -Wstack-usage=512 -fstack-usage`
- Frame limit (when supported): `-Wframe-larger-than=512`
- `MDRV_WERROR=ON` (default): adds `-Werror`.

### C++17 Compatibility Flags (`$<$<COMPILE_LANGUAGE:CXX>:...>`)
- Enabled automatically whenever the CMake project loads `CXX`:
  `-Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion -Wcast-qual
  -Wcast-align -Wundef -Wpointer-arith -Wvla -Wfloat-equal -Wdouble-promotion
  -Wformat=2 -Wswitch-enum -Wnull-dereference -Wstrict-aliasing=2 -Woverloaded-virtual
  -Wnon-virtual-dtor` (+ GCC `-Wduplicated-cond -Wduplicated-branches -Wlogical-op` and `-Werror`).
- Independent header verification (`tools/check_headers.py`) compiles every public header twice
  in both `-std=c11` and `-std=c++17` with `-pedantic-errors -Werror` and strict warning flags.

### Include Isolation
- `third_party/` (CMSIS) is included as `SYSTEM` by A1 so vendor headers do not emit warnings.
- `include/`, `src/`, and `boards/` are never included as `SYSTEM`.

## 2. `clang-tidy` Configuration ([`.clang-tidy`](../../.clang-tidy))

- Scope: `HeaderFilterRegex: '(^|[\\/])(include[\\/]mdrv|src|boards)[\\/].*'` analyzes project
  code and headers while excluding `third_party/`.
- CI runs `python tools/run_clang_tidy.py --warnings-as-errors` (zero findings tolerated;
  `--export-fixes-dir` writes YAML triage artifacts without auto-applying edits).
- **Enabled check groups**: `clang-analyzer-*`, `bugprone-*`, `cert-*`, `misc-*` (including
  `misc-no-recursion`), `performance-*`, `portability-*`, plus selected `readability-*` and
  `hicpp-*` checks (`readability-function-size`, `readability-identifier-naming`,
  `readability-braces-around-statements`, `readability-uppercase-literal-suffix`,
  `hicpp-signed-bitwise`, `hicpp-no-assembler`, `hicpp-multiway-paths-covered`).
- **Explicitly disabled checks & rationale** (pending formal ADR confirmation in P0/P1):
  1. `-misc-include-cleaner`: CMSIS device headers provide types, IRQns, and bitmasks via umbrella
     headers (`stm32f1xx.h` -> `stm32f103xb.h`), causing false-positive direct-include diagnostics.
  2. `-bugprone-easily-swappable-parameters`: public API functions follow A1's fixed
     `(handle, buf, len, timeout_ms)` and `(addr, clear_mask, set_mask)` conventions where adjacent
     integer/pointer parameters are mandated by the frozen C API.
  3. `-clang-analyzer-security.insecureAPI.DeprecatedOrUnsafeBufferHandling`: flags standard C11
     `memcpy`/`memset` in favor of Annex K `memcpy_s`, which is absent in embedded `newlib-nano`.
- **Naming enforcement (`readability-identifier-naming`)**: `lower_case` for functions, variables,
  parameters, local/static constants, structs, unions, enums, and typedefs; `UPPER_CASE` for
  global constants, enum constants, and macros.

## 3. `cppcheck`, GCC `-fanalyzer`, and Python Gates

- **cppcheck**: `--std=c11 --enable=warning,style,performance,portability --inconclusive
  --inline-suppr --error-exitcode=1 --suppressions-list=ci/cppcheck/suppressions.txt -i third_party`.
  Only `missingIncludeSystem` is listed globally in `ci/cppcheck/suppressions.txt`.
- **GCC `-fanalyzer`**: executed on real object-producing host builds
  (`cmake -S . -B build/fanalyzer -G Ninja -DMDRV_BUILD_TESTS=ON -DMDRV_WERROR=ON -DCMAKE_C_FLAGS="-fanalyzer -Werror"`,
  not `-fsyntax-only`) covering `src/core/`, `src/<periph>/`, shimmed `src/port/`, and host test
  targets. Board startup vectors (`boards/*/startup.c`) contain intentional `for (;;)` halt loops
  that trigger GCC `-Werror=analyzer-infinite-loop` on `arm-none-eabi-gcc`.
- **Coverage completeness (`tools/check_analyzed_files.py`)**: host builds exclude firmware-only
  `boards/*/*.c` and freestanding `src/core/libc_min.c`, so CI and `quality_gate.py`
  (`--preset static-analysis` / `--preset ci` / `--ci-presets`) pass `host-test` plus all three
  cross debug compile DBs (`bluepill-debug`, `blackpill-debug`, `h743-debug`).
- **Clang-tidy (`tools/run_clang_tidy.py`)**: uses a Clang-configured host compile DB
  (`build/static-clang`) in CI to avoid GCC-only warning/stack flags; accepts repeatable
  `--compile-db` paths for multi-DB triage.
- **MISRA compliance scope**: `clang-tidy` + `cppcheck` provide a **MISRA-like embedded subset**,
  NOT formal MISRA-C:2012/2023 certification; `mdrv` never claims formal MISRA compliance without
  a licensed rule-text audit.
- **Custom Python gates (`tools/`)**: `check_layers.py`, `check_forbidden.py`,
  `check_suppressions.py`, `check_headers.py`, `check_negative_compile.py`,
  `check_complexity.py`, `check_analyzed_files.py`, `check_symbols.py`.

## 4. Suppression Policy (Enforced by `tools/check_suppressions.py`)

- **Allowed inline format**:
  - `// NOLINT(<exact-check>): <reason> — ADR-XXXX` (or `ISSUE-NNN`)
  - `// NOLINTNEXTLINE(<exact-check>): <reason> — ADR-XXXX`
  - `// cppcheck-suppress <exact-id> // <reason> — ADR-XXXX`
  - `#pragma GCC|clang diagnostic ignored "-W..." // <reason> — ADR-XXXX`
- **Strictly forbidden**: `NOLINTBEGIN`/`NOLINTEND`, bare `NOLINT`, wildcard `NOLINT(*)`,
  `cppcheck-suppress *`, `-w`, `-Wno-error`, and unannotated `-Wno-*` flags.
