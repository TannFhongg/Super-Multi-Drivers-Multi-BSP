# Timing — I2C SCL generation (v1 CCR/TRISE, v2 TIMINGR)

Sources: RM0008 Rev 21 §26.6.2 (`I2C_CR2.FREQ`), §26.6.8 (`I2C_CCR`), §26.6.9
(`I2C_TRISE`), DS5319 Table 41; RM0383 Rev 4 §18.6.8–§18.6.10, DS10314 Table 58;
RM0433 Rev 9 §47.4.3, §47.4.9, §47.9.5, §47.4.10 Tables 391–393.

## 1. I2C v1 (F1, F4) — `i2c_v1.c`

### 1.1 `I2C_CR2.FREQ[5:0]`

`FREQ` = APB1 clock frequency in MHz, allowed range 2..50 MHz (RM0008 §26.6.2,
RM0383 §18.6.2: "minimum allowed frequency is 2 MHz, the maximum frequency is limited
by the maximum APB frequency and cannot exceed 50 MHz"). `FREQ` must be programmed
before `PE = 1` and must match the real PCLK1: `freq_mhz = PCLK1 / 1 000 000`; the
driver requires `2 <= freq_mhz <= 50` and `PCLK1 % 1 000 000 == 0`? — the RM says
"configured with the APB clock frequency value"; a non-integer MHz is truncated
(RM0008 §26.6.2 lists only integer MHz encodings 2..50). A2 proposes to use
`PCLK1 / 1_000_000` (integer division) and to reject `PCLK1 < 2 MHz` or `>= 51 MHz`
with `MDRV_ERR_ARG` (open-questions OQ-02 for truncation vs rejection).

### 1.2 `I2C_CCR` (RM0008 §26.6.8, RM0383 §18.6.8)

- Standard mode (`F/S = 0`): `T_high = CCR * T_PCLK1`, `T_low = CCR * T_PCLK1`
  → `f_SCL = PCLK1 / (2 * CCR)`, so `CCR = round(PCLK1 / (2 * f_SCL))` with
  **`CCR >= 4`** (minimum allowed value 0x04).
- Fast mode (`F/S = 1`), `DUTY = 0` (t_low/t_high = 2): `T_high = CCR * T_PCLK1`,
  `T_low = 2 * CCR * T_PCLK1` → `f_SCL = PCLK1 / (3 * CCR)`, so
  `CCR = round(PCLK1 / (3 * f_SCL))` with `CCR >= 4` (RM0008 §26.6.8: "The minimum
  allowed value is 0x04, except in FAST DUTY mode where the minimum allowed value is
  0x01").
- Fast mode, `DUTY = 1` (16/9): `T_high = 9 * CCR * T_PCLK1`, `T_low = 16 * CCR *
  T_PCLK1` → `f_SCL = PCLK1 / (25 * CCR)`, `CCR = round(PCLK1 / (25 * f_SCL))`,
  `CCR >= 1`.
- `CCR` is 12 bits (`CCR[11:0]`); reject `CCR > 0xFFF` with `MDRV_ERR_ARG`.
- A2 proposes `DUTY = 0` for v1.0 fast mode (simpler, same as ST examples) and
  documents the choice; `DUTY = 1` is optional.

Also RM0008 §26.6.8 notes: "fPCLK1 must be at least 2 MHz to achieve Sm mode I2C
frequencies. It must be at least 4 MHz to achieve Fm mode I2C frequencies. It must be
a multiple of 10 MHz to reach the 400 kHz maximum I2C Fm mode clock."

### 1.3 `I2C_TRISE` (RM0008 §26.6.9, RM0383 §18.6.9)

`TRISE = (t_rise_max / T_PCLK1) + 1`, programmed with the integer part:
- Standard mode: `t_rise_max = 1000 ns` → `TRISE = PCLK1_MHz + 1`.
- Fast mode: `t_rise_max = 300 ns` → `TRISE = (300 ns * PCLK1) + 1` (integer part).
- Example from RM0008: `FREQ = 0x08` (PCLK1 = 8 MHz, T = 125 ns), Sm: `1000/125 + 1 =
  9` → `TRISE = 0x09`.
- `TRISE[5:0]` is 6 bits: reject values > 63 with `MDRV_ERR_ARG`.

### 1.4 Worked examples (v1)

| Family | PCLK1 (Hz) | mode | target SCL | FREQ | CCR | DUTY | F/S | TRISE | actual SCL |
|---|---|---|---|---|---|---|---|---|---|
| F1 BluePill | 36 000 000 | Standard | 100 kHz | 36 | 180 (0xB4) | 0 | 0 | 37 | 100 000 |
| F1 BluePill | 36 000 000 | Fast | 400 kHz | 36 | 30 (0x1E) | 0 | 1 | 11 | 400 000 |
| F4 BlackPill | 50 000 000 | Standard | 100 kHz | 50 | 250 (0xFA) | 0 | 0 | 51 | 100 000 |
| F4 BlackPill | 50 000 000 | Fast | 400 kHz | 50 | 42 (0x2A) | 0 | 1 | 16 | 396 825 |
| F1 BluePill | 36 000 000 | Fast | 100 kHz | 36 | 120 (0x78) | 0 | 1 | 11 | 100 000 |

(`CCR = round(36e6 / (3 * 400e3)) = round(30) = 30`; `TRISE = (300e-9 * 36e6) + 1 = 10.8
+ 1 = 11` integer part; F4 50 MHz Fm: `CCR = round(50e6/(3*400e3)) = round(41.67) = 42`,
`SCL = 50e6/(3*42) = 396 825`, `TRISE = 300e-9*50e6 + 1 = 16`.)

## 2. I2C v2 (H7) — `i2c_v2.c` (RM0433 §47.4.9, §47.9.5, §47.4.10)

### 2.1 Equations (RM0433 §47.4.9)

```
t_PRESC  = (PRESC + 1) * t_I2CCLK
t_SCLL   = (SCLL + 1) * t_PRESC
t_SCLH   = (SCLH + 1) * t_PRESC
t_SCL    = t_SYNC1 + t_SYNC2 + [(SCLH + 1) + (SCLL + 1)] * t_PRESC
t_SCLDEL = (SCLDEL + 1) * t_PRESC         (data setup, impacts t_SU;DAT)
t_SDADEL = SDADEL * t_PRESC + t_I2CCLK    (data hold, impacts t_HD;DAT)
```

`t_SYNC1 + t_SYNC2 >= 4 * t_I2CCLK` (RM0433 §47.4.10 notes 2–4); the tables use a
positive margin. With `t_SYNC1 + t_SYNC2 ≈ 4 * t_I2CCLK`:

```
t_SCL ≈ [(SCLH + 1) + (SCLL + 1) + 4] * t_PRESC
```

### 2.2 Constraints

- Clock requirements (RM0433 §47.4.3): `t_I2CCLK < (t_LOW - t_filters) / 4` and
  `t_I2CCLK < t_HIGH`; `t_PCLK < (4/3) * t_SCL`.
- ES0392 2.19.3: `t_SU;DAT` must be `>= 1` I2C kernel clock period: minimum
  `i2c_ker_ck` is 4 MHz (Sm, t_SU;DAT = 250 ns), 10 MHz (Fm, 100 ns), 20 MHz (Fm+,
  50 ns).
- `PRESC` 4 bits (0..15), `SCLL`/`SCLH` 8 bits (0..255), `SCLDEL`/`SDADEL` 4 bits
  (0..15).
- `t_SCLDEL >= t_r(max) + t_SU;DAT(min)`; `t_SDADEL` between `t_f(max) + t_HD;DAT(min)
  - t_AF(min)` and `t_HD;DAT(max)` (RM0433 §47.4.9 conditions).
- Bus timing targets (RM0433 §47.4.9 Table "I2C timings"): Sm `t_LOW >= 4.7 µs`,
  `t_HIGH >= 4.0 µs`, `t_r <= 1000 ns`, `t_f <= 300 ns`, `t_SU;DAT >= 250 ns`,
  `t_HD;STA >= 4.0 µs`, `t_SU;STA >= 4.7 µs`, `t_SU;STO >= 4.0 µs`; Fm `t_LOW >= 1.3
  µs`, `t_HIGH >= 0.6 µs`, `t_r <= 300 ns`, `t_f <= 300 ns`, `t_SU;DAT >= 100 ns`,
  `t_HD;STA >= 0.6 µs`, `t_SU;STA >= 0.6 µs`, `t_SU;STO >= 0.6 µs`; Fm+ `t_LOW >= 0.5
  µs`, `t_HIGH >= 0.26 µs`, `t_r <= 120 ns`, `t_SU;DAT >= 50 ns`.

### 2.3 Proposed integer algorithm (to be validated against RM Tables 391–393 in P1)

Given `f_I2CCLK` (Hz), target `scl_hz`, mode (Sm/Fm/Fm+):

1. Pick the smallest `PRESC` (0..15) such that `t_PRESC` allows `SCLL+SCLH+2` to fit in
   the 8-bit counters with the required duty split:
   `PRESC = 0` while `f_I2CCLK / scl_hz / 4 > 255`? — more precisely:
   `period_ticks = f_I2CCLK / (scl_hz * (PRESC + 1))`; require `period_ticks >= 4`
   (the 4 sync ticks) and `(period_ticks - 4) <= 510` (two 8-bit counters). Choose the
   smallest `PRESC` that satisfies this and keeps `t_I2CCLK <= min(t_LOW, t_HIGH)/4`
   style constraints (with margin).
2. `low_ticks  = round((period_ticks - 4) * t_LOW / (t_LOW + t_HIGH))` and
   `high_ticks = (period_ticks - 4) - low_ticks` with `t_LOW:t_HIGH` = 1:1 for Sm and
   2:1 for Fm/Fm+ (from the standard minimum ratios: Sm 4.7:4.0 ≈ 1:1; Fm 1.3:0.6 ≈
   2:1; Fm+ 0.5:0.26 ≈ 2:1).
   `SCLL = low_ticks - 1`, `SCLH = high_ticks - 1`, clamped to `[0, 255]`.
3. `SCLDEL = ceil(t_r(max) + t_SU;DAT(min)) / t_PRESC) - 1` (RM0433 §47.4.9:
   `SCLDEL >= (t_r + t_SU;DAT) / t_PRESC - 1`), clamped to `[0, 15]`.
4. `SDADEL = ceil((t_f(max) + t_HD;DAT(min)) / t_PRESC)` (RM0433 §47.4.9 lower bound
   `SDADEL >= (t_f(max) + t_HD;DAT(min) - t_AF(min) - (DNF+3)*t_I2CCLK) / t_PRESC`),
   clamped to `[0, 15]`; if the lower bound exceeds 15 → `MDRV_ERR_ARG` or increase
   `PRESC`.
5. Result `TIMINGR = (PRESC << 28) | (SCLDEL << 20) | (SDADEL << 16) | (SCLH << 8) |
   SCLL`.
6. Verify `f_SCL_actual = f_I2CCLK / ((PRESC + 1) * (SCLL + SCLH + 2 + 4))` is within
   ±X % of target (proposed: actual <= target and target - actual <= 2 %; OQ-03).

This is an A2-proposed algorithm; the RM does not prescribe one (it refers to
CubeMX). P1 will validate it against RM0433 §47.4.10 Tables 391–393 (8/16/48 MHz
examples) as golden vectors; discrepancies go to `open-questions.md`.

### 2.4 RM0433 §47.4.10 reference values (to use as golden vectors)

| f_I2CCLK | Mode | PRESC | SCLL | SCLH | SDADEL | SCLDEL |
|---|---|---|---|---|---|---|
| 8 MHz | Sm 100 kHz | 0x1 | 0x13 | 0xF | 0x2 | 0x4 |
| 8 MHz | Fm 400 kHz | 0x0 | 0x9 | 0x3 | 0x1 | 0x3 |
| 8 MHz | Fm+ 500 kHz | 0x0 | 0x6 | 0x3 | 0x0 | 0x1 |
| 16 MHz | Sm 100 kHz | 0x3 | 0x13 | 0xF | 0x2 | 0x4 |
| 16 MHz | Fm 400 kHz | 0x1 | 0x9 | 0x3 | 0x2 | 0x3 |
| 16 MHz | Fm+ 1000 kHz | 0x0 | 0x4 | 0x2 | 0x0 | 0x2 |
| 48 MHz | Sm 100 kHz | 0xB | 0x13 | 0xF | 0x2 | 0x4 |
| 48 MHz | Fm 400 kHz | 0x5 | 0x9 | 0x3 | 0x3 | 0x3 |
| 48 MHz | Fm+ 1000 kHz | 0x5 | 0x3 | 0x1 | 0x0 | 0x1 |

Note these reference values are for 10/100/400/500/1000 kHz columns in the RM tables;
the A2 algorithm does not need to reproduce CubeMX values bit-for-bit, only meet the
bus timing constraints.

## 3. Common notes

- Clock stretching: the timeout in `mdrv_i2c_*` includes the time the target holds SCL
  low; the hardware does not report stretching separately on v1 (no flag) and on v2 it
  simply waits (SCL released only when the counter expires and SCL is high).
- `FREQ`/`CCR`/`TRISE`/`FLTR` (v1) and `TIMINGR`/`ANFOFF`/`DNF` (v2) can only be
  programmed with `PE = 0` (RM0008 §26.6.8, RM0383 §18.6.10, RM0433 §47.4.5).
