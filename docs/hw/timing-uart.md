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

In terms of the register value:

```
OVER8 = 0:  baud = f_CK / BRR                    BRR = round(f_CK / baud)
OVER8 = 1:  baud = f_CK / D,  D = 8 * mantissa + frac3
            raw = round(2 * f_CK / baud)         (raw = 16 * USARTDIV)
            mantissa = raw >> 4, frac4 = raw & 0xF
            BRR = (mantissa << 4) | (frac4 >> 1)  (BRR[3] = 0, BRR[2:0] = frac3)
            D   = 8 * mantissa + frac3
```

`USART_BRR` layout (RM0008 §27.6.3, RM0383 §19.6.3, RM0433 §48.8.5): `BRR[15:4]` =
mantissa (12 bits), `BRR[3:0]` = fraction (4 bits) when `OVER8 = 0`; when `OVER8 = 1`
`BRR[2:0]` = fraction (3 bits) and **`BRR[3]` must be kept cleared** ("DIV_Fraction3
bit is not considered and must be kept cleared").

RM0383 §19.3.4 examples reproduced by this arithmetic:

- OVER8=0, `USARTDIV = 25.62` → fraction `16 * 0.62 = 9.92 → 10 (0xA)`, mantissa 25 →
  `BRR = 0x19A`. Rounding carry: `16 * 0.99 = 15.84 → 16` overflows the 4-bit fraction
  and increments the mantissa (`50.99 → 0x330`); the combined integer rounding above
  performs this carry automatically.
- OVER8=1, `USARTDIV = 25.62` → `8 * 0.62 = 4.96 → 5`, mantissa 25 → `BRR = 0x195`
  (mantissa `0x19`, frac3 = 5), i.e. USARTDIV = 25 + 5/8 = 25.625. With the formula
  above: raw = round(16 × 25.62) = 410 = 0x19A; mantissa = 0x19, frac4 = 0xA,
  frac3 = 0xA >> 1 = 5 → BRR = 0x195. Same result.

### H7 (`uart_v2`)

RM0433 §48.5.7: `usart_ker_ck_pres = usart_ker_ck / prescaler`, where `USART_PRESC`
(RM0433 §48.8.14) divides `usart_ker_ck` by one of `/1, /2, /4, /6, /8, /10, /12, /16,
/32, /64, /128, /256` (`PRESCALER[3:0]` = 0..11; other values behave as `/256`).
The same BRR formulas apply with `f_CK = usart_ker_ck_pres`:

```
OVER8 = 0:  baud = usart_ker_ck / (prescaler * BRR)
OVER8 = 1:  baud = usart_ker_ck / (prescaler * D),  D = 8 * mantissa + frac3
```

RM0433 §48.5.7 (p. 2034): "When OVER8 = 0, BRR = USARTDIV. When OVER8 = 1: BRR[2:0] =
USARTDIV[3:0] shifted 1 bit to the right, BRR[3] must be kept cleared, BRR[15:4] =
USARTDIV[15:4]."

`USART_PRESC` can only be written with `UE = 0` (RM0433 §48.8.14).

RM0433 §48.5.7 worked examples (reproduced exactly by the arithmetic above):

| f_usart_ker_ck_pres | baud | OVER8 | raw | BRR | actual |
|---|---|---|---|---|---|
| 8 MHz | 9600 | 0 | 8 000 000 / 9600 = 833.33 → 833 | 0x0341 | 9603.84 |
| 8 MHz | 9600 | 1 | 2 × 8 000 000 / 9600 = 1666.67 → 1667 (0x683) | 0x0681 (0x683[3:0]=3 >> 1 = 1) | 9603.84 |
| 48 MHz | 921 600 | 0 | 48 000 000 / 921 600 = 52.08 → 52 | 0x0034 | 923 076.92 |
| 48 MHz | 921 600 | 1 | 2 × 48 000 000 / 921 600 = 104.17 → 104 (0x68) | 0x0064 (0x68[3:0]=8 >> 1 = 4) | 923 076.92 |

## 2. Range and error checks

- Inputs: `f_CK > 0`, `baud > 0`.
- **Minimum USARTDIV**: RM0433 §48.5.7 (p. 2034): "In case of oversampling by 16 and 8,
  USARTDIV must be greater than or equal to 16." In register-value terms this is the
  raw value `raw = round(f_CK / baud)` for OVER8=0 and `raw = round(2 * f_CK / baud)`
  for OVER8=1, so `raw >= 16`. This matches RM0383 §19.3.4 ("maximum speed is limited
  to maximum fPCLK/16" for OVER8=0, "up to fPCLK/8" for OVER8=1) and the RM0433
  examples (`BRR = 0x34 = 52` for 48 MHz/921600 is valid). `raw < 16` →
  `MDRV_ERR_ARG`.
- **Maximum USARTDIV**: `raw <= 0xFFFF` (16-bit BRR; 12-bit mantissa + fraction). For
  OVER8=1 the effective max is `raw = 0xFFFF` → mantissa 0xFFF, frac3 7 → BRR 0xFFF7.
  `raw > 0xFFFF` → `MDRV_ERR_ARG`.
- **Actual baud and error** (integer, `uint64_t`):
  - OVER8=0: `D = BRR`; `err_num = |f_CK - baud * D|`; `err_permille = (err_num *
    1000) / (baud * D)`.
  - OVER8=1: `D = 8 * mantissa + frac3`; same formula with `D`.
  - `actual = f_CK / D` (rounded for display only; comparison uses the integer
    numerator).
- **Baud error threshold**: A2 proposes `err_permille <= 20` (2 %) for v1.0 — to be
  confirmed by ADR (open-questions OQ-10). Exceeding it returns `MDRV_ERR_ARG` before
  touching registers (02 §3.4).
- `OVER8=1` on F1: not available. The v0.1 `mdrv_uart_config_t` has no OVER8 field, so
  the driver uses OVER16 on F1/F4/H7 unless A1 adds a field (OQ-11); the math function
  takes an `over8` flag so both encodings are tested.
- On H7 the prescaler is selected before the BRR calculation: try `PRESCALER` = 0..11
  (divider 1, 2, 4, 6, 8, 10, 12, 16, 32, 64, 128, 256) and choose the first for which
  `raw` is in range and the error is within the threshold (smallest divider that gives
  `raw >= 16`; if none fits, `MDRV_ERR_ARG`). The math function returns the chosen
  `prescaler_code` (0..11) and `BRR`.

## 3. Worked examples (review values; golden vectors generated in P1)

OVER16 (`OVER8 = 0`): `BRR = round(f_CK / baud)`, `actual = f_CK / BRR`,
error = `|actual - baud| * 100 / baud` %.

| Family | f_CK (Hz) | baud | OVER8 | PRESC | BRR | actual baud | error |
|---|---|---|---|---|---|---|---|
| F1 BluePill | 72 000 000 (PCLK2, USART1) | 115200 | 0 | — | 625 (0x0271) | 115 200.00 | 0 % |
| F1 BluePill | 36 000 000 (PCLK1, USART2/3) | 115200 | 0 | — | 313 (0x0139) | 115 015.97 | 0.16 % |
| F4 BlackPill | 50 000 000 (PCLK1) | 115200 | 0 | — | 434 (0x01B2) | 115 207.37 | 0.006 % |
| F4 BlackPill | 100 000 000 (PCLK2) | 115200 | 0 | — | 868 (0x0364) | 115 207.37 | 0.006 % |
| H7 | 120 000 000 | 115200 | 0 | /1 (0) | 1042 (0x0412) | 115 163.15 | 0.032 % |
| H7 | 120 000 000 | 921600 | 0 | /1 (0) | 130 (0x0082) | 923 076.92 | 0.16 % |
| H7 | 120 000 000 | 9 600 000 | 0 | /1 (0) | round(12.5) = 12/13 < 16 | — | `MDRV_ERR_ARG` (raw < 16) |
| H7 | 120 000 000 | 115200 | 0 | /12 (6) | f_pres = 10 MHz → 87 (0x0057) | 114 942.53 | 0.22 % |
| H7 | 8 000 000 | 9600 | 0 | /1 (0) | 833 (0x0341) | 9603.84 | 0.04 % |
| H7 | 48 000 000 | 921600 | 0 | /1 (0) | 52 (0x0034) | 923 076.92 | 0.16 % |

OVER8 (`OVER8 = 1`, F4 and H7): `raw = round(2 * f_CK / baud)`, `BRR = (raw & 0xFFF0) |
((raw & 0xF) >> 1)`, `D = 8 * (raw >> 4) + ((raw & 0xF) >> 1)`, `actual = f_CK / D`.

| Family | f_CK (Hz) | baud | OVER8 | raw | BRR | D | actual baud | error |
|---|---|---|---|---|---|---|---|---|
| F4 BlackPill | 50 000 000 (PCLK1) | 115200 | 1 | 868 (0x364) | 0x0362 | 434 | 115 207.37 | 0.006 % |
| F4 BlackPill | 100 000 000 (PCLK2) | 921600 | 1 | 217 (0x0D9) | 0x00D4 | 108 | 925 925.93 | 0.47 % |
| H7 | 48 000 000 | 921600 | 1 | 104 (0x068) | 0x0064 | 52 | 923 076.92 | 0.16 % |
| H7 | 8 000 000 | 9600 | 1 | 1667 (0x683) | 0x0681 | 833 | 9603.84 | 0.04 % |
| H7 | 120 000 000 | 9 600 000 | 1 | 25 (0x019) | 0x0014 | 12 | 10 000 000.00 | 4.17 % (exceeds 2 % threshold → rejected) |

Note the F4 OVER8 rows: `D = 434` equals the OVER16 BRR for 50 MHz/115200 (434), and
`D = 108` vs OVER16 BRR 108/109 for 100 MHz/921600 — OVER8 halves `raw` granularity
but the effective divisor is the same order of magnitude; the benefit is a higher
maximum baud (`f_CK / 8` instead of `f_CK / 16`), at the cost of receiver tolerance
(RM0383 §19.3.4).

The exact integer vectors will be generated by A3's Python model from these formulas in
P1 and checked into `tests/models/vectors/`; the tables above are for review only.

## 4. H7 kernel clock note

`board_periph_clock_hz(MDRV_PERIPH_UART, id)` must return `usart_ker_ck` (after the
`USART16SEL`/`USART234578SEL` mux). The driver divides it by the selected `PRESC`
value internally; the port passes `usart_ker_ck` to the math function together with the
chosen prescaler.
