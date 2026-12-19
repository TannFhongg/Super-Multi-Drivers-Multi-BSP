# ADR-0014 — GNU libgcc runtime for firmware compiler helper calls

- **Status:** Accepted
- **Date:** 2026-12-19
- **Phase:** P1
- **Related:** ADR-0013 (UART baud arithmetic), ADR-0012 (firmware linking)

## Context

Firmware links with `-nostdlib` and must not use newlib/HAL (project rules).
GCC can still emit calls to compiler runtime helpers that are not part of the
user code, for example `__aeabi_uldivmod` for 64-bit integer division. The
ADR-0013 UART baud calculation (`uint64_t` rounded division) is such a case:
with volatile inputs a release build of `examples/uart_echo` on `bluepill`
failed to link with `undefined reference to __aeabi_uldivmod`. P0 did not
exercise 64-bit division so the missing runtime library went unnoticed.

## Decision

- `mdrv_add_board()` links the GNU compiler runtime (`gcc`, resolved by the
  Arm toolchain to `libgcc`) last on every firmware link line:
  `libmdrv_board.a -Wl,--whole-archive libmdrv.a -Wl,--no-whole-archive
  libmdrv_core.a -lgcc`.
- `mdrv::core` is listed explicitly before `gcc` so libgcc also follows any
  helper reference from core objects, not only from the driver archive or
  example objects.
- `-nostdlib` remains in the firmware link options; no newlib, libc or libm
  is added. Only compiler runtime helpers (e.g. integer division) are pulled
  from libgcc. `tools/check_symbols.py` continues to reject heap/stdio and
  soft-float symbols (`__aeabi_d*`/`__aeabi_f*`).
- Host/test targets are unaffected; they keep their normal host runtime and
  sanitizer/coverage interface targets (REQ-QA-ARCH-004).

## Consequences

- 64-bit integer division and other compiler helpers link on F1, F4 and H743
  without changing the portable algorithms or adding newlib.
- Link order is preserved outside `--whole-archive`, so `--gc-sections` and
  the strong IRQ handler behavior of ADR-0012 are unchanged.
- Blink images without helper references keep the same sizes (BluePill 1932 B,
  BlackPill 2488 B, H743 3404 B in P1; H743 includes +28 B from the P1
  UART4/5/8 pinmux table, unrelated to `-lgcc`).
- Future float/double code would still be rejected by project rules and
  `check_symbols.py`; this ADR only authorizes the compiler runtime archive.

## Alternatives considered

- Link `gcc` on the `mdrv` target: rejected (would affect host targets and did
  not guarantee placement after `mdrv_core` in transitive order).
- Reimplement 64-bit division in `src/core`: rejected (duplicates compiler
  runtime, error-prone, unnecessary code on M0/M3/M4/M7).
- Drop `-nostdlib` or add `newlib-nano`: rejected (violates the bare-metal,
  no-stdlib project constraint and enlarges scope).
