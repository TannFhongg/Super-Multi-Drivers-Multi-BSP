# Timing — USART/UART baud rate generation

Sources: RM0008 Rev 21 §27.3.4, §27.6.3 (F1); RM0383 Rev 4 §19.3.4, §19.6.3, §19.6.4
(F4); RM0433 Rev 9 §48.5.7 (pages 2034–2035), §48.8.5, §48.8.14 (H7). DS5319 /
DS10314 for electrical context.

All math is integer-only (`uint64_t` intermediates) and lives in a pure function in
`src/uart/` (no register access) so it can be tested with fake clocks.

## 1. Formula

### F1 and F4 (`uart_v1`)

- F1 has no `OVER8` (RM0008 §27.3.4; `stm32f103xb.h` has no `USART_CR1_OVER8`):
  oversampling by 16 only.
- F4 supports `OVER8 = 0` (16×) and `OVER8 = 1` (8×) (RM0383 §19.3.4, §19.6.4).

RM0383 §19.3.4 Equation 1 (standard USART):

```
OVER8 = 0:  baud = f_CK / (16 * USARTDIV)        (USARTDIV = BRR / 16)
OVER8 = 1:  baud = f_CK / (8  * USARTDIV)        (USARTDIV = mantissa + frac3 / 8)
```

Let `D` be the integer divisor such that `baud = f_CK / D`:

```
OVER8 = 0:  D = 16 * USARTDIV = BRR             (units of 1/16)
OVER8 = 1:  D = 8  * USARTDIV = 8*mantissa + frac3  (units of 1/8)
```

**Rounding (F4, OVER8=1).** Round `f_CK / baud` directly to the nearest integer `D`
(units of 1/8 of USARTDIV), then pack `D` into `USART_BRR`:

```
D      = round_nearest(f_CK / baud)        (integer, half-up)
mant   = D >> 3                            (12-bit mantissa)
frac3  = D & 0x7                           (3-bit fraction)
BRR    = (mant << 4) | frac3               (BRR[3] = 0)
```

OVER8=0 is the same rule with `D = BRR = round_nearest(f_CK / baud)` (units of 1/16).
So both modes use one rounding rule — round the divisor `D` to nearest — and differ
only in how `D` is packed into `BRR` (`OVER8=0`: `BRR = D`; `OVER8=1`: `BRR =
((D >> 3) << 4) | (D & 7)`).

`USART_BRR` layout (RM0008 §27.6.3, RM0383 §19.6.3, RM0433 §48.8.5): `BRR[15:4]` =
mantissa (12 bits), `BRR[3:0]` = fraction (4 bits) when `OVER8 = 0`; when `OVER8 = 1`
`BRR[2:0]` = fraction (3 bits) and **`BRR[3]` must be kept cleared** ("DIV_Fraction3
bit is not considered and must be kept cleared").

Why not `raw = round(2*f_CK/baud)` then shift: for 100 MHz / 921 600 baud OVER8,
`f_CK/baud = 108.5069…`; the nearest `D` is **109** (`BRR = ((109 >> 3) << 4) | (109 &
7) = (13 << 4) | 5 = 0x0D5`, `actual = 100 000 000 / 109 = 917 431.19`, error 0.45 %).
Rounding `2*f_CK/baud = 217.0139 → 217 (0xD9)` and shifting right gives `BRR = 0xD4`
→ `D = 8*13 + 4 = 108` (`actual = 925 925.93`, error 0.47 %) — a different, less
accurate divisor. Direct rounding of `D` is the rule.

RM0383 §19.3.4 examples reproduced by this arithmetic:

- OVER8=0, `USARTDIV = 25.62`: `D = round(16 × 25.62) = round(409.92) = 410 (0x19A)` →
  `BRR = 0x19A`. Carry: `USARTDIV = 50.99`: `D = round(16 × 50.99) = round(815.84) =
  816 = 0x330` → `BRR = 0x330` (fraction overflow carries into the mantissa
  automatically).
- OVER8=1, `USARTDIV = 25.62`: `D = round(8 × 25.62) = round(204.96) = 205 = 0xC D` →
  `mant = 205 >> 3 = 25 (0x19)`, `frac3 = 205 & 7 = 5` → `BRR = 0x195` (mantissa `0x19`,
  frac3 = 5), i.e. USARTDIV = 25 + 5/8 = 25.625. Matches RM0383 §19.3.4 Example 2.

### H7 (`uart_v2`) — separate raw encoding (RM0433 §48.5.7, §48.8.5)

RM0433 §48.5.7: `usart_ker_ck_pres = usart_ker_ck / prescaler`, where `USART_PRESC`
(RM0433 §48.8.14) divides `usart_ker_ck` by one of `/1, /2, /4, /6, /8, /10, /12, /16,
/32, /64, /128, /256` (`PRESCALER[3:0]` = 0..11; other values behave as `/256`).
The same `baud = f_pres / D` relation applies with `f_pres = usart_ker_ck / prescaler`.

RM0433 §48.8.5 defines the register as a plain 16-bit `BRR[15:0]`, with the OVER8=1
encoding described as: `BRR[15:4] = USARTDIV[15:4]`, `BRR[2:0] = USARTDIV[3:0] >> 1`,
`BRR[3] = 0`. RM0433 §48.5.7 (p. 2034) states: "When OVER8 = 0, BRR = USARTDIV. When
OVER8 = 1: BRR[2:0] = USARTDIV[3:0] shifted 1 bit to the right; BRR[3] must be kept
cleared; BRR[15:4] = USARTDIV[15:4]." The packing is therefore identical to F4:

```
OVER8 = 0:  BRR = round_nearest(f_pres / baud)
OVER8 = 1:  D   = round_nearest(f_pres / baud)
            BRR = ((D >> 3) << 4) | (D & 7)       (BRR[3] = 0)
```

RM0433 §48.5.7 worked examples (reproduced exactly by the arithmetic above):

| f_usart_ker_ck_pres | baud | OVER8 | D = round(f/baud) | BRR | actual |
|---|---|---|---|---|---|
| 8 MHz | 9600 | 0 | 833 | 0x0341 | 9603.84 |
| 8 MHz | 9600 | 1 | 833 = 0x341 → mant 0x68, frac3 1 | 0x0681 | 9603.84 |
| 48 MHz | 921 600 | 0 | 52 | 0x0034 | 923 076.92 |
| 48 MHz | 921 600 | 1 | 52 = 0x34 → mant 0x6, frac3 4 | 0x0064 | 923 076.92 |

(The RM's intermediate line "USARTDIV = 2 * 8 000 000 / 9600 = 1666.67 → 1667 (0x683),
BRR[3:0] = 0x3 >> 1 = 0x1, BRR = 0x681" is the same result expressed as a 16×-scaled
USARTDIV; `D = round(f/baud) = 833` packs to the same 0x0681. `1667 >> 1 = 833`.)

`USART_PRESC` can only be written with `UE = 0` (RM0433 §48.8.14).

## 2. Range and error checks

- Inputs: `f_CK > 0`, `baud > 0`; for H7, `f_pres = usart_ker_ck / prescaler` must be
  computed without loss: keep the integer pair `(usart_ker_ck, prescaler)` and use
  `D = round_nearest(usart_ker_ck / (baud * prescaler))` — i.e.
  `D = (usart_ker_ck + (baud * prescaler) / 2) / (baud * prescaler)` in `uint64_t`
  (`usart_ker_ck <= 480 MHz`, `baud * prescaler <= 2^32 * 256` fits in `uint64_t`
  because `baud <= usart_ker_ck / 8` for a valid solution; check `baud * prescaler`
  for overflow first with `baud > UINT64_MAX / prescaler`).
- **Minimum divisor**:
  - **F1/F4 (fractional USARTDIV >= 1)**: the RM does not state a numeric USARTDIV
    minimum for F1/F4; the documented speed limit is `f_CK / 16` (OVER8=0) and
    `f_CK / 8` (OVER8=1) (RM0383 §19.3.4), which corresponds to `USARTDIV >= 1`:
    OVER8=0 `D = 16 * USARTDIV >= 16` → `BRR >= 0x10`; OVER8=1 `D = 8 * USARTDIV >= 8`
    → `mantissa >= 1` → `BRR >= 0x10`. So the F1/F4 check is **`BRR_raw >= 0x10`**
    (`USARTDIV >= 1`), and `D >= 16` (OVER8=0) or `D >= 8` (OVER8=1).
  - **H7 (raw USARTDIV >= 16)**: RM0433 §48.5.7 (p. 2034): "In case of oversampling by
    16 and 8, USARTDIV must be greater than or equal to 16." Here `USARTDIV` is the
    raw register value written to `BRR` (for OVER8=0, `BRR = USARTDIV`; for OVER8=1 the
    raw 16-bit value after packing: `BRR[15:4] = USARTDIV[15:4]`, `BRR[2:0] =
    USARTDIV[3:0] >> 1`). The check is therefore **`BRR >= 16` (0x10)** on the raw
    16-bit `BRR` value in both modes — NOT `16 * USARTDIV >= 16` for OVER8=1 (that
    would wrongly reject RM0433's own example `48 MHz / 921 600` with `BRR = 0x64`).
    For OVER8=0 this means `D >= 16` (max baud `f_pres / 16`); for OVER8=1 it means
    `mantissa >= 1`, i.e. `D >= 8` (max baud `f_pres / 8`), consistent with RM0433
    §48.5.6 ("up to usart_ker_ck_pres/8" for OVER8=1, `usart_ker_ck_pres/16` for
    OVER8=0). `BRR < 0x10` → `MDRV_ERR_ARG`.
- **Maximum divisor**: `BRR <= 0xFFFF` (16-bit register; 12-bit mantissa + fraction).
  OVER8=0: `D = BRR <= 0xFFFF`. OVER8=1: `D = 8*mantissa + frac3 <= 8*0xFFF + 7 =
  0x7FFF` → `BRR = ((D>>3)<<4)|(D&7) <= 0xFFF7`. Exceeding → `MDRV_ERR_ARG`.
- **Actual baud and error threshold — exact comparison.** The driver must compare
  the error against 2 % without truncating: `err_permille = floor(...) <= 20` would
  accept errors up to 2.0999 % (e.g. 50 MHz, OVER16, 3 062 500 baud, D = 16:
  `|50 000 000 - 3 062 500 * 16| / (3 062 500 * 16) = 1 000 000 / 49 000 000 =
  2.0408 %`, which must FAIL). Use cross-multiplication in `uint64_t`:

  ```
  num = |f_CK - baud * D|              (for H7: |usart_ker_ck - baud * prescaler * D|)
  den = baud * D                        (for H7: baud * prescaler * D)
  pass  <=>  num * 1000 <= 20 * den   <=>  num * 50 <= den
  ```

  Bounds: `f_CK <= 480 MHz` (H7 `usart_ker_ck`), `baud <= f_CK / 8` for a valid
  solution, `D <= 0xFFFF`, `prescaler <= 256`. Worst-case `baud * D` for OVER8=0 is
  `(f_CK/16) * 0xFFFF <= 480e6/16 * 65535 ≈ 1.97e12`; `num * 50 <= 480e6 * 50 =
  2.4e10`; for H7 `baud * prescaler * D <= usart_ker_ck * D <= 480e6 * 65535 ≈ 3.1e13`;
  all fit in `uint64_t` (`1.8e19`). Check `baud * prescaler` overflow first:
  `baud > UINT64_MAX / prescaler` → `MDRV_ERR_ARG`.
  `pass` means `num * 50 <= den`, i.e. error <= 2.000 % exactly (2.0408 % fails;
  1.9608 % passes). `err_permille` / percent are computed only for reporting/display
  (`(num * 1000) / den` floor), never for the threshold decision.
- **Baud error threshold**: 2 % — **accepted in ADR-0013** (closes OQ-10). Exceeding it
  returns `MDRV_ERR_ARG` before touching registers (02 §3.4). Implemented by
  `mdrv_uart_baud_calc()` in `src/uart/uart.c` with the exact cross-multiplication
  above.
- `OVER8=1` on F1: not available. **ADR-0013** (closes OQ-11): UART v1.0 always uses
  OVER16 (`OVER8=0`) on F1/F4/H7; the v0.1 `mdrv_uart_config_t` has no OVER8 field.
  The F4/H7 `OVER8` bit is kept 0 by the backends (RM0383 §19.6.4, RM0433 §48.8.1).
  The H7 `7E1`/`7O1` formats use M[1:0]=01 + PCE=1 (8-bit word: 7 data + parity, RM0433
  Table 408) and `7N1` uses M[1:0]=10; F1/F4 support 7E1/7O1 via M=0 + PCE=1 and reject
  7N1. 9-bit formats (9N1/9E1/9O1) return `MDRV_ERR_UNSUPPORTED` on all families because
  the byte-oriented `uint8_t` API cannot carry 9 data bits without truncation.
- On H7 the prescaler is selected before the BRR calculation: try `PRESCALER` = 0..11
  (divider 1, 2, 4, 6, 8, 10, 12, 16, 32, 64, 128, 256) and choose the first for which
  `BRR` is in range (`BRR >= 0x10`, `D <= 0xFFFF` / `0x7FFF`) and the exact error test
  passes. If none fits → `MDRV_ERR_ARG`. The math function returns the chosen
  `prescaler_code` (0..11) and `BRR`.

## 3. Worked examples (review values; golden vectors generated in P1)

OVER16 (`OVER8 = 0`): `D = BRR = round(f_CK / baud)`, `actual = f_CK / BRR`,
error = `|actual - baud| * 100 / baud` % (display only).

| Family | f_CK (Hz) | baud | OVER8 | PRESC | BRR | actual baud | error | <= 2 %? |
|---|---|---|---|---|---|---|---|---|
| F1 BluePill | 72 000 000 (PCLK2, USART1) | 115200 | 0 | — | 625 (0x0271) | 115 200.00 | 0 % | pass |
| F1 BluePill | 36 000 000 (PCLK1, USART2/3) | 115200 | 0 | — | 313 (0x0139) | 115 015.97 | 0.16 % | pass |
| F4 BlackPill | 50 000 000 (PCLK1) | 115200 | 0 | — | 434 (0x01B2) | 115 207.37 | 0.0064 % | pass |
| F4 BlackPill | 100 000 000 (PCLK2) | 115200 | 0 | — | 868 (0x0364) | 115 207.37 | 0.0064 % | pass |
| F4 BlackPill | 100 000 000 (PCLK2) | 921600 | 0 | — | 109 (0x006D) | 917 431.19 | 0.4523 % | pass |
| F4 BlackPill | 50 000 000 (PCLK1) | 3 062 500 | 0 | — | 16 (0x0010) | 3 125 000.00 | 2.0408 % | **FAIL** (`num*50 > den`: 50e6 > 49e6) |
| H7 | 120 000 000 | 115200 | 0 | /1 (0) | 1042 (0x0412) | 115 163.15 | 0.032 % | pass |
| H7 | 120 000 000 | 921600 | 0 | /1 (0) | 130 (0x0082) | 923 076.92 | 0.16 % | pass |
| H7 | 120 000 000 | 9 600 000 | 0 | /1 (0) | round(12.5) = 12/13 → BRR < 0x10 | — | — | `MDRV_ERR_ARG` (raw BRR < 16) |
| H7 | 120 000 000 | 115200 | 0 | /12 (6) | f_pres = 10 MHz → 87 (0x0057) | 114 942.53 | 0.22 % | pass |
| H7 | 8 000 000 | 9600 | 0 | /1 (0) | 833 (0x0341) | 9603.84 | 0.04 % | pass (RM example) |
| H7 | 48 000 000 | 921600 | 0 | /1 (0) | 52 (0x0034) | 923 076.92 | 0.16 % | pass (RM example) |
| H7 | 120 000 000 | 7 500 000 | 0 | /1 (0) | 16 (0x0010) | 7 500 000.00 | 0 % | pass (max speed f/16) |

OVER8 (`OVER8 = 1`, F4 and H7): `D = round(f_CK / baud)`, `BRR = ((D >> 3) << 4) |
(D & 7)`, `actual = f_CK / D`.

| Family | f_CK (Hz) | baud | OVER8 | D | BRR | actual baud | error | <= 2 %? |
|---|---|---|---|---|---|---|---|---|
| F4 BlackPill | 50 000 000 (PCLK1) | 115200 | 1 | 434 | 0x0362 | 115 207.37 | 0.0064 % | pass |
| F4 BlackPill | 100 000 000 (PCLK2) | 921600 | 1 | **109** | **0x00D5** | 917 431.19 | 0.4523 % | pass |
| F4 BlackPill | 72 000 000 (PCLK2) | 9 000 000 | 1 | 8 | 0x0010 | 9 000 000.00 | 0 % | pass (max speed f/8) |
| F4 BlackPill | 100 000 000 (PCLK2) | 6 000 000 | 1 | 17 | 0x0021 | 5 882 352.94 | 1.9608 % | pass (1.96 % <= 2 %) |
| F4 BlackPill | 50 000 000 (PCLK1) | 6 000 000 | 1 | 8 | 0x0010 | 6 250 000.00 | 4.1667 % | **FAIL** (> 2 %) |
| H7 | 48 000 000 | 921600 | 1 | 52 | 0x0064 | 923 076.92 | 0.16 % | pass (RM example) |
| H7 | 8 000 000 | 9600 | 1 | 833 | 0x0681 | 9603.84 | 0.04 % | pass (RM example) |
| H7 | 120 000 000 | 15 000 000 | 1 | 8 | 0x0010 | 15 000 000.00 | 0 % | pass (max speed f/8) |
| H7 | 120 000 000 | 9 600 000 | 1 | 13 | 0x0015 | 9 230 769.23 | 3.8462 % | **FAIL** (> 2 %) |
| H7 | 120 000 000 | 115200 | 1 | 1042 | 0x0822 | 115 163.15 | 0.032 % | pass |

Notes:
- F4 100 MHz / 921 600 OVER8: nearest `D = 109`, `BRR = 0x00D5` (not `D = 108`, `BRR
  = 0x00D4` from the shifted-`raw` method). `D = 109` is the same divisor as OVER16
  (`BRR = 0x006D`), so both modes give 917 431.19 baud (0.45 %). The benefit of OVER8
  is the maximum baud (`f_CK / 8`), at lower receiver tolerance (RM0383 §19.3.4).
- F4 50 MHz / 3 062 500 OVER16: `D = 16` gives 3 125 000 baud; exact error is
  `1 000 000 / 49 000 000 = 2.0408 % > 2 %` → rejected. A truncated
  `err_permille = 20 <= 20` check would wrongly accept it.
- H7 120 MHz / 9 600 000 OVER8: `D = 13` (`BRR = 0x15`) gives 9 230 769 baud, 3.85 %
  error → rejected; at this clock the valid max is 15 Mbaud (`D = 8`).

The exact integer vectors will be generated by A3's Python model from these formulas in
P1 and checked into `tests/models/vectors/`; the tables above are for review only.

## 4. H7 kernel clock note

`board_periph_clock_hz(MDRV_PERIPH_UART, id)` must return `usart_ker_ck` (after the
`USART16SEL`/`USART234578SEL` mux). The driver divides it by the selected `PRESC`
value internally; the port passes `usart_ker_ck` to the math function together with the
chosen prescaler.
