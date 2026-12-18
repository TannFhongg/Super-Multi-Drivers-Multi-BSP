# Timing — I2C SCL generation (v1 CCR/TRISE, v2 TIMINGR)

Sources: RM0008 Rev 21 §26.6.2 (`I2C_CR2.FREQ`), §26.6.8 (`I2C_CCR`), §26.6.9
(`I2C_TRISE`), DS5319 Table 41; RM0383 Rev 4 §18.6.8–§18.6.10, DS10314 Table 58;
RM0433 Rev 9 §47.4.3, §47.4.9 (pages 1956–1958, 1971–1972), §47.9.5, §47.4.10
Tables 391–393 (pages 1982–1984).

## 1. I2C v1 (F1, F4) — `i2c_v1.c`

### 1.1 `I2C_CR2.FREQ[5:0]`

`FREQ` = APB1 clock frequency in MHz, allowed range 2..50 MHz (RM0008 §26.6.2,
RM0383 §18.6.2: "minimum allowed frequency is 2 MHz, the maximum frequency is limited
by the maximum APB frequency and cannot exceed 50 MHz"). The register lists integer
MHz encodings only (0b000010 = 2 MHz … 0b110010 = 50 MHz). `FREQ` must be programmed
before `PE = 1` and must match the real PCLK1.

Driver rule: `freq_mhz = PCLK1 / 1 000 000` (integer division). Reject
`PCLK1 < 2 MHz` or `PCLK1 > 50 MHz` with `MDRV_ERR_ARG`. If `PCLK1 % 1 000 000 != 0`
the RM does not define the fractional behaviour — A2 proposes to reject (return
`MDRV_ERR_ARG`) rather than silently truncate; open-questions OQ-02. All board clocks
in scope (36 MHz PCLK1 on F1, 50 MHz PCLK1 on F4) are exact MHz values.

### 1.2 `I2C_CCR` (RM0008 §26.6.8, RM0383 §18.6.8)

- Standard mode (`F/S = 0`): `T_high = CCR * T_PCLK1`, `T_low = CCR * T_PCLK1`
  → `f_SCL = PCLK1 / (2 * CCR)`.
- Fast mode (`F/S = 1`), `DUTY = 0` (t_low/t_high = 2): `T_high = CCR * T_PCLK1`,
  `T_low = 2 * CCR * T_PCLK1` → `f_SCL = PCLK1 / (3 * CCR)`.
- Fast mode, `DUTY = 1` (16/9): `T_high = 9 * CCR * T_PCLK1`, `T_low = 16 * CCR *
  T_PCLK1` → `f_SCL = PCLK1 / (25 * CCR)`.

**Rounding — never exceed the bus limit.** `f_SCL` is the bus clock; overshooting the
requested `scl_hz` (e.g. asking 400 kHz and getting 420 kHz) violates the I2C
specification maximum. The integer rule is therefore **ceiling** division:

```
CCR = ceil(PCLK1 / (div * scl_hz)) = (PCLK1 + div*scl_hz - 1) / (div*scl_hz)
div = 2 (Sm), 3 (Fm DUTY=0), 25 (Fm DUTY=1)
actual = PCLK1 / (div * CCR)   (<= scl_hz)
```

Bounds: `CCR >= 4` for Sm and Fm DUTY=0 (RM0008 §26.6.8: "minimum allowed value is
0x04, except in FAST DUTY mode where the minimum allowed value is 0x01"); `CCR >= 1`
for Fm DUTY=1; `CCR <= 0xFFF` (12 bits). `CCR < min` or `CCR > 0xFFF` → `MDRV_ERR_ARG`
(clock/SCL combination infeasible). The RM also states minimum clock conditions
(RM0008 §26.6.8; DS5319 Table 41 note 2 / DS10314 Table 58 note 2): PCLK1 >= 2 MHz
for Sm and PCLK1 >= 4 MHz for Fm; the driver checks them directly (`MDRV_ERR_ARG`
below the minimum). For 400 kHz Fm with `DUTY=0` the ceiling rule gives `CCR = 30` at
36 MHz (400 kHz exactly) and `CCR = 42` at 50 MHz (396.8 kHz, below the limit).

A2 proposes `DUTY = 0` for v1.0 fast mode (same as ST examples); `DUTY = 1` is
optional.

### 1.3 `I2C_TRISE` (RM0008 §26.6.9, RM0383 §18.6.9)

`TRISE = (t_rise_max / T_PCLK1) + 1`, programmed with the integer part ("If the
result is not an integer, TRISE[5:0] must be programmed with the integer part, in order
to respect the tHIGH parameter"):
- Standard mode: `t_rise_max = 1000 ns` → `TRISE = floor(1000 ns * PCLK1 / 1e9) + 1`
  (= PCLK1_MHz + 1 for exact MHz clocks).
- Fast mode: `t_rise_max = 300 ns` → `TRISE = floor(300 ns * PCLK1 / 1e9) + 1`.
- Example from RM0008: `FREQ = 0x08` (PCLK1 = 8 MHz, T = 125 ns), Sm: `1000/125 + 1 =
  9` → `TRISE = 0x09`.
- `TRISE[5:0]` is 6 bits: reject values > 63 with `MDRV_ERR_ARG`.

### 1.4 Worked examples (v1)

Ceiling rule, `DUTY = 0` for Fm; `TRISE = floor(t_rise * PCLK1 / 1e9) + 1`.

| Family | PCLK1 (Hz) | mode | target SCL | FREQ | div | CCR | F/S | DUTY | TRISE | actual SCL | error |
|---|---|---|---|---|---|---|---|---|---|---|---|
| F1 BluePill | 36 000 000 | Standard | 100 kHz | 36 | 2 | 180 (0xB4) | 0 | 0 | 37 | 100 000 | 0 % |
| F1 BluePill | 36 000 000 | Fast | 400 kHz | 36 | 3 | 30 (0x1E) | 1 | 0 | 11 | 400 000 | 0 % |
| F4 BlackPill | 50 000 000 | Standard | 100 kHz | 50 | 2 | 250 (0xFA) | 0 | 0 | 51 | 100 000 | 0 % |
| F4 BlackPill | 50 000 000 | Fast | 400 kHz | 50 | 3 | 42 (0x2A) | 1 | 0 | 16 | 396 825 | −0.79 % |
| F1 BluePill | 36 000 000 | Fast | 100 kHz | 36 | 3 | 120 (0x78) | 1 | 0 | 11 | 100 000 | 0 % |

Note: at 50 MHz Fm 400 kHz, `ceil(50e6 / (3 * 400e3)) = ceil(41.67) = 42` →
`SCL = 50e6 / (3 * 42) = 396 825 Hz` (below 400 kHz, as required). Round-to-nearest
would overshoot in other cases: e.g. 10 MHz / 400 kHz Fm, round gives `CCR = 8`
(`SCL = 416.7 kHz`, over the limit) while ceiling gives `CCR = 9` (`370.4 kHz`), so
ceiling is the rule used.

## 2. I2C v2 (H7) — `i2c_v2.c` (RM0433 §47.4.9, §47.9.5, §47.4.10)

### 2.1 Equations (RM0433 §47.4.9 pages 1971–1972, §47.9.5)

```
t_PRESC  = (PRESC + 1) * t_I2CCLK
t_SCLL   = (SCLL + 1) * t_PRESC
t_SCLH   = (SCLH + 1) * t_PRESC
t_SCL    = t_SYNC1 + t_SYNC2 + [(SCLH + 1) + (SCLL + 1)] * t_PRESC
t_SCLDEL = (SCLDEL + 1) * t_PRESC         (data setup, impacts t_SU;DAT)
t_SDADEL = SDADEL * t_PRESC + t_I2CCLK    (data hold, impacts t_HD;DAT)
```

**`t_SYNC1 + t_SYNC2` is NOT a multiple of `t_PRESC`.** RM0433 §47.4.9 (p. 1971):
each of tSYNC1 and tSYNC2 includes 2–3 `i2c_ker_ck` periods of synchronization plus
the SCL edge/filter delays; the RM0433 §47.4.10 table notes give the minimum
`t_SYNC1 + t_SYNC2 = 4 * t_I2CCLK` (not `4 * t_PRESC`) and the table examples use
larger values: 1000 ns for Sm (100 kHz) and 750 ns / 655 ns / 250 ns for Fm/Fm+
depending on clock. So:

```
t_SCL = t_SYNC + (SCLH + 1 + SCLL + 1) * t_PRESC,   t_SYNC >= 4 * t_I2CCLK
```

For a target `t_SCL_target = 1 / scl_hz` and chosen `PRESC`:

```
counter_ticks = floor((t_SCL_target - t_SYNC_used) / t_PRESC)
              = (scl_hz * (PRESC+1) * ... )   // computed in integers below
```

with `t_SYNC_used` a per-mode constant chosen by the driver from the RM0433 §47.4.10
table notes (Sm: 1000 ns; Fm: 750 ns; Fm+: 655 ns at 8 MHz, 500 ns at 16 MHz, 250 ns
at 48 MHz). The RM gives no analytic formula for tSYNC1/tSYNC2; the constants are
documented and the golden vectors are the RM tables. This choice is recorded in OQ-04.

### 2.2 Constraints (RM0433 §47.4.3 p. 1954, §47.4.9 pp. 1956–1958, §47.9.5)

- Clock: `t_I2CCLK < (t_LOW - t_filters) / 4` and `t_I2CCLK < t_HIGH`; `t_PCLK <
  (4/3) * t_SCL`.
- ES0392 2.19.3: `t_SU;DAT` must be `>= 1` I2C kernel clock period → minimum
  `i2c_ker_ck` 4 MHz (Sm, t_SU;DAT 250 ns), 10 MHz (Fm, 100 ns), 20 MHz (Fm+, 50 ns).
- Field widths: `PRESC` 4 bits (0..15), `SCLL`/`SCLH` 8 bits (0..255), `SCLDEL`/`SDADEL`
  4 bits (0..15).
- `SCLDEL` (RM0433 §47.4.9 p. 1957): `SCLDEL >= (t_r(max) + t_SU;DAT(min)) / t_PRESC
  - 1`.
- `SDADEL` (RM0433 §47.4.9 p. 1956–1957):
  lower bound `SDADEL >= (t_f(max) + t_HD;DAT(min) - t_AF(min) - (DNF + 3) * t_I2CCLK)
  / t_PRESC`;
  upper bound `SDADEL <= (t_HD;DAT(max) - t_AF(max) - (DNF + 4) * t_I2CCLK) / t_PRESC`
  (the tVD;DAT form: `(t_VD;DAT(max) - t_r(max) - t_AF(max) - (DNF + 4) * t_I2CCLK) /
  t_PRESC`, which may be violated when NOSTRETCH = 0).
- Bus timing targets (RM0433 §47.4.9 Table "I2C timings" p. 1973): Sm `t_LOW >= 4.7 µs`,
  `t_HIGH >= 4.0 µs`, `t_r <= 1000 ns`, `t_f <= 300 ns`, `t_SU;DAT >= 250 ns`,
  `t_HD;STA >= 4.0 µs`, `t_SU;STA >= 4.7 µs`, `t_SU;STO >= 4.0 µs`; Fm `t_LOW >= 1.3
  µs`, `t_HIGH >= 0.6 µs`, `t_r <= 300 ns`, `t_f <= 300 ns`, `t_SU;DAT >= 100 ns`,
  `t_HD;STA >= 0.6 µs`, `t_SU;STA >= 0.6 µs`, `t_SU;STO >= 0.6 µs`; Fm+ `t_LOW >= 0.5
  µs`, `t_HIGH >= 0.26 µs`, `t_r <= 120 ns`, `t_SU;DAT >= 50 ns`.

### 2.3 Integer algorithm (A2-proposed; RM does not prescribe one — it refers to CubeMX)

Given `f_I2CCLK` (Hz), target `scl_hz`, mode (Sm/Fm/Fm+):

1. Choose the smallest `PRESC` (0..15) such that the counter budget fits. Work in
   integer nanoseconds per prescaled tick: `t_presc_ns = (PRESC + 1) * 1e9 / f_I2CCLK`
   (keep the remainder with a `uint64_t` numerator to avoid rounding drift). With
   `t_SCL_target_ns = 1e9 / scl_hz` and `t_SYNC_ns` from the table above, require
   `t_SCL_target_ns > t_SYNC_ns` and
   `counter_ticks = (t_SCL_target_ns - t_SYNC_ns) / t_presc_ns` in `2..510`
   (SCLL + SCLH + 2, each field 0..255). If no `PRESC` fits → `MDRV_ERR_ARG`.
2. Split `counter_ticks` into low/high ticks with the standard duty ratio:
   Sm `t_LOW:t_HIGH = 4.7:4.0` (≈1:1, use 1:1); Fm `1.3:0.6` (≈2:1); Fm+ `0.5:0.26`
   (≈2:1):
   `low_ticks = (counter_ticks * low_w) / (low_w + high_w)` (integer division),
   `high_ticks = counter_ticks - low_ticks`; `SCLL = low_ticks - 1`,
   `SCLH = high_ticks - 1` (both fields are 8-bit; step 1 rejects `counter_ticks >
   510`, so no clamping is needed).
3. `SCLDEL = ceil((t_r(max) + t_SU;DAT(min)) / t_PRESC) - 1`, clamped to `[0, 15]`;
   if the required value exceeds 15, increase `PRESC`.
4. `SDADEL = ceil((t_f(max) + t_HD;DAT(min)) / t_PRESC)` (with filters disabled,
   `DNF = 0`, `t_AF = 0`; the lower bound from §2.2), clamped to `[0, 15]`; if the
   lower bound exceeds 15, increase `PRESC`.
5. `TIMINGR = (PRESC << 28) | (SCLDEL << 20) | (SDADEL << 16) | (SCLH << 8) | SCLL`.
6. Verify `t_SCL_actual = t_SYNC + (SCLL + SCLH + 2) * t_PRESC` gives
   `f_SCL_actual = 1 / t_SCL_actual <= scl_hz` and within the error threshold (OQ-03).

This is an A2-proposed algorithm; P1/P2 will validate it against RM0433 §47.4.10
Tables 391–393 as golden vectors; discrepancies go to `open-questions.md` (OQ-03,
OQ-04).

### 2.4 RM0433 §47.4.10 reference values (golden vectors; pages 1982–1984)

Table 391 (f_I2CCLK = 8 MHz):

| Mode / SCL | PRESC | SCLL | SCLH | SDADEL | SCLDEL | t_SCLL | t_SCLH | t_SCL (table) | t_SYNC used |
|---|---|---|---|---|---|---|---|---|---|
| Sm 100 kHz | 0x1 | 0x13 (19) | 0xF (15) | 0x2 | 0x4 | 20 × 250 ns = 5.0 µs | 16 × 250 ns = 4.0 µs | ~10 µs | 1000 ns |
| Fm 400 kHz | 0x0 | 0x9 (9) | 0x3 (3) | 0x1 | 0x3 | 10 × 125 ns = 1250 ns | 4 × 125 ns = 500 ns | ~2.5 µs | 750 ns |
| Fm+ 500 kHz | 0x0 | 0x6 (6) | 0x3 (3) | 0x0 | 0x1 | 7 × 125 ns = 875 ns | 4 × 125 ns = 500 ns | ~2.0 µs | 655 ns |
| Sm 10 kHz | 0x1 | 0xC7 | 0xC3 | 0x2 | 0x4 | 200 × 250 ns = 50 µs | 196 × 250 ns = 49 µs | ~100 µs | 1000 ns |

Table 392 (f_I2CCLK = 16 MHz):

| Mode / SCL | PRESC | SCLL | SCLH | SDADEL | SCLDEL | t_SCLL | t_SCLH | t_SCL (table) | t_SYNC used |
|---|---|---|---|---|---|---|---|---|---|
| Sm 100 kHz | 0x3 | 0x13 | 0xF | 0x2 | 0x4 | 5.0 µs | 4.0 µs | ~10 µs | 1000 ns |
| Fm 400 kHz | 0x1 | 0x9 | 0x3 | 0x2 | 0x3 | 1250 ns | 500 ns | ~2.5 µs | 750 ns |
| Fm+ 1000 kHz | 0x0 | 0x4 | 0x2 | 0x0 | 0x2 | 5 × 62.5 ns = 312.5 ns | 3 × 62.5 ns = 187.5 ns | ~1.0 µs | 500 ns |

Table 393 (f_I2CCLK = 48 MHz):

| Mode / SCL | PRESC | SCLL | SCLH | SDADEL | SCLDEL | t_SCLL | t_SCLH | t_SCL (table) | t_SYNC used |
|---|---|---|---|---|---|---|---|---|---|
| Sm 100 kHz | 0xB | 0x13 | 0xF | 0x2 | 0x4 | 5.0 µs | 4.0 µs | ~10 µs | 1000 ns |
| Fm 400 kHz | 0x5 | 0x9 | 0x3 | 0x3 | 0x3 | 1250 ns | 500 ns | ~2.5 µs | 750 ns |
| Fm+ 1000 kHz | 0x5 | 0x3 | 0x1 | 0x0 | 0x1 | 500 ns | 250 ns | ~1.0 µs | 250 ns |

The table's `t_SCL` values are computed as `t_SYNC_used + t_SCLL + t_SCLH` and are
consistent with the notes (`t_SYNC = 4 * t_I2CCLK` minimum = 500 ns at 8 MHz, 250 ns
at 16 MHz, 83.3 ns at 48 MHz; the example values used are 1000/750/655/500/250 ns as
shown). The A2 algorithm does not need to reproduce CubeMX values bit-for-bit, only
meet the bus timing constraints and stay `<= scl_hz`.

## 3. Common notes

- Clock stretching: the timeout in `mdrv_i2c_*` includes the time the target holds SCL
  low; the hardware does not report stretching separately on v1 (no flag) and on v2 it
  simply waits (SCL released only when the counter expires and SCL is high).
- `FREQ`/`CCR`/`TRISE`/`FLTR` (v1) and `TIMINGR`/`ANFOFF`/`DNF` (v2) can only be
  programmed with `PE = 0` (RM0008 §26.6.8, RM0383 §18.6.10, RM0433 §47.4.5).
- `TIMINGR.PRESC` scales only the counters (`t_PRESC`), never `t_SYNC1/t_SYNC2`.
