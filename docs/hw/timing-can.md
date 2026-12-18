# Timing — CAN bit timing (bxCAN BTR, FDCAN NBTP)

Sources: RM0008 Rev 21 §24.7.7 (Figure 234), §24.9.2 (`CAN_BTR`); RM0433 Rev 9 §56.4.2
("Bit timing", p. 2483), §56.5.7 (`FDCAN_NBTP`, p. 2526), §56.5.3 (`FDCAN_DBTP`).

## 1. bxCAN — F1 `can_bxcan.c` (RM0008 §24.7.7)

```
t_q          = (BRP + 1) * t_PCLK1
t_BS1        = t_q * (TS1 + 1)         TS1[3:0] = 0..15  (1..16 t_q)
t_BS2        = t_q * (TS2 + 1)         TS2[2:0] = 0..7   (1..8 t_q)
NominalBitTime = 1*t_q (SYNC_SEG) + t_BS1 + t_BS2
BaudRate     = 1 / NominalBitTime
SJW          = t_q * (SJW + 1)         SJW[1:0] = 0..3   (1..4 t_q)
```

So with `N = 1 + (TS1+1) + (TS2+1) = TS1 + TS2 + 3` time quanta per bit:

```
BaudRate = PCLK1 / ((BRP + 1) * (TS1 + TS2 + 3))
sample_point = (1 + TS1 + 1) / N = (TS1 + 2) / N
```

`BRP[9:0]` = 0..1023, `TS1` bits 19:16, `TS2` bits 22:20, `SJW` bits 25:24, `LBKM`(30),
`SILM`(31) (RM0008 §24.9.2; CMSIS `CAN_BTR_*_Pos`).

### Selection rule (integer, exact comparisons)

Inputs: `PCLK1` (APB1, Hz), `bitrate` (bit/s), `sample_point_permille` (target SP,
e.g. 875).

1. **Range of N**: RM0008 §24.7.7 gives BS1 1..16 tq and BS2 1..8 tq, so the register
   fields allow `N = TS1 + TS2 + 3` in `3..25`. The ISO 11898-1 / CiA bit-timing
   recommendation is a minimum of 8 tq per bit; A2 adopts **`N` in `8..25`** for
   v1.0 (OQ-13). `N < 8` candidates are not generated.
2. For each `N` in 8..25, exact division: `PCLK1 % (bitrate * N) == 0` and
   `brp1 = PCLK1 / (bitrate * N)` in `1..1024` (`BRP = brp1 - 1`).
   Fallback when no exact candidate exists: allow the smallest `brp1` in `1..1024`
   with exact error test `|PCLK1 - bitrate * N * brp1| * 200 <= bitrate * N * brp1`
   (error <= 0.5 % exactly, cross-multiplied in `uint64_t`; no truncation).
3. For each `(N, brp1)`, enumerate `TS2` in 0..7 and `TS1 = N - TS2 - 3` in 0..15.
   Sample-point error is compared exactly: `sp_err_num = |1000 * (TS1 + 2) - N *
   sample_point_permille|` (numerator over `N * 1000`); compare candidates by
   cross-multiplication `a_num * b_N` vs `b_num * a_N` — no division.
4. Rank candidates by: smallest `sp_err_num / N` (exact cross-multiplication), then
   largest `N` (more timing resolution), then smallest bitrate error. If no candidate
   → `MDRV_ERR_ARG` (infeasible timing for the clock/bitrate).
5. `SJW`: `t_SJW = (SJW + 1) t_q` must be `<= t_BS2 = (TS2 + 1) t_q` and `<= 4 t_q`;
   A2 selects **`SJW_field = min(3, TS2)`** (`t_SJW = min(4, TS2 + 1) t_q`), always
   `<= TS2 + 1` and within the 2-bit field. The selected `SJW_field` is reported per
   example below.

### Worked examples (bxCAN, PCLK1 = 36 MHz on BluePill)

Exact-division rule, `N` in 8..25, target SP 87.5 %, ranking as in step 4; `SJW_field =
min(3, TS2)`.

| bitrate | N | BRP+1 | BRP | TS1 | TS2 | SP | SP error vs 87.5 % | actual | bitrate error | SJW_field | SJW tq |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 500 kbit/s | 8 | 9 | 8 | 5 | 0 | 7/8 = 87.5 % | 0 permille | 500 000 | 0 % | 0 | 1 |
| 125 kbit/s | 16 | 18 | 17 | 12 | 1 | 14/16 = 87.5 % | 0 permille | 125 000 | 0 % | 1 | 2 |
| 250 kbit/s | 16 | 9 | 8 | 12 | 1 | 14/16 = 87.5 % | 0 permille | 250 000 | 0 % | 1 | 2 |
| 1 Mbit/s (SP 87.5 % target) | 18 | 2 | 1 | 14 | 1 | 16/18 = 88.89 % | 13.9 permille (250/18) | 1 000 000 | 0 % | 1 | 2 |
| 1 Mbit/s (SP 75 % target) | 12 | 3 | 2 | 7 | 2 | 9/12 = 75.0 % | 0 permille | 1 000 000 | 0 % | 2 | 3 |

Exact SP error for the 1 Mbit/s / 87.5 % row: `|1000*16 - 18*875| = 250`, over `18*1000`
→ `250/18 = 13.89` permille = 1.39 percentage points (88.89 % vs 87.5 %). At 36 MHz
this is the closest exact candidate with N in 8..25; N = 9 (BRP+1 = 4, TS1 = 6, TS2 =
0, SP 88.89 %) has the same SP error and is rejected only by the "largest N" tie-break.
Exact vectors will come from A3's model in P3.

## 2. FDCAN — H7 `can_fdcan.c` (RM0433 §56.5.7 p. 2526)

```
t_q = (NBRP + 1) / f_fdcan_ker_ck
bit_time = (NTSEG1 + NTSEG2 + 3) * t_q      (RM0433 §56.5.7: "4 to 81 tq")
NTSEG1[7:0] = 0..255 (tBS1 = (NTSEG1 + 1) * tq)
NTSEG2[6:0] = 0..127 (tBS2 = (NTSEG2 + 1) * tq)
NSJW[6:0] = 0..127, t_SJW = (NSJW + 1) * tq, "must be smaller than NTSEG2"
NBRP[8:0] = 0..511 (tq = (NBRP + 1) / f_fdcan_ker_ck)
```

**NSJW constraint (strict).** RM0433 §56.5.7: "Must be smaller than NTSEG2, valid
values are 0 to 127." This is a strict inequality on the field values:
`NSJW < NTSEG2`. Consequences: `NTSEG2 = 0` is invalid and must be **rejected before
any subtraction** (`NTSEG2 - 1` must not be evaluated for `NTSEG2 = 0`); for a valid
`NTSEG2 >= 1`, choose `NSJW = min(3, NTSEG2 - 1)` (so `t_SJW <= 4 tq` and
`NSJW <= NTSEG2 - 1`, i.e. `t_SJW <= t_BS2`). **RM discrepancy:** the reset value
`NBTP = 0x0600 0A03` decodes to `NSJW = 0x03`, `NTSEG2 = 0x03` — `NSJW == NTSEG2`,
which violates the strict "smaller than NTSEG2" rule. The reset value is the
hardware reset state (not a configuration the driver generates); a driver-generated
configuration for the same 8 MHz / 500 kbit/s / 75 % case must use `NTSEG2 = 3`,
`NSJW = 2` (`0x0400 0A03`). Recorded in `open-questions.md` OQ-13.

**RM0433 §56.4.2 vs §56.5.7 discrepancy.** The functional text (§56.4.2, p. 2483)
says BS1 is 1..16 tq and BS2 is 1..8 tq (same as bxCAN), while the register
description (§56.5.7) gives 8-bit `NTSEG1` (0..255) and 7-bit `NTSEG2` (0..127) and
a bit-time range of 4..81 tq. The register description is authoritative for the
fields; the driver uses `N = NTSEG1 + NTSEG2 + 3` in `4..81`, `NTSEG1` 0..255,
`NTSEG2` 0..127 (OQ-13).

```
BaudRate = f_fdcan_ker_ck / ((NBRP + 1) * (NTSEG1 + NTSEG2 + 3))
sample_point = (1 + NTSEG1 + 1) / (NTSEG1 + NTSEG2 + 3) = (NTSEG1 + 2) / N
```

Selection: same integer search as bxCAN with `N` in `4..81`, `NBRP + 1` in `1..512`,
`NTSEG1` 0..255, `NTSEG2` 1..127 (`NTSEG2 = 0` rejected by the NSJW rule), exact
division preferred (same exact 0.5 % fallback as bxCAN, cross-multiplied),
`NSJW = min(3, NTSEG2 - 1)`.

### Worked examples (FDCAN)

| kernel clock | bitrate | target SP | N | NBRP | NTSEG1 | NTSEG2 | SP | SP error vs target | NSJW | note |
|---|---|---|---|---|---|---|---|---|---|---|
| 8 MHz | 500 kbit/s | 75 % | 16 | 0 | 10 | 3 | 12/16 = 75.0 % | 0 | 2 | generated valid config for the RM reset-value rate (`0x0400 0A03`); the RM reset value itself is `NSJW = 3` (`0x0600 0A03`) and violates `NSJW < NTSEG2` |
| 8 MHz | 500 kbit/s | 87.5 % | 16 | 0 | 12 | 1 | 14/16 = 87.5 % | 0 | 0 | `8e6/(500e3*16) = 1`; `NTSEG2 = 1` → `NSJW = min(3, 0) = 0` |
| 48 MHz | 500 kbit/s | 87.5 % | 48 | 1 | 40 | 5 | 42/48 = 87.5 % | 0 | 3 | `48e6/(500e3*48) = 2` (N = 48 chosen over N = 16 on the "largest N" tie-break; N = 16, NBRP = 5 also exact) |
| 48 MHz | 1 Mbit/s | 87.5 % | 48 | 0 | 40 | 5 | 42/48 = 87.5 % | 0 | 3 | `48e6/(1e6*48) = 1` |

(With the "largest N on equal SP" tie-break, 48 MHz / 500 kbit/s picks N = 48,
NBRP = 1; N = 16, NBRP = 5 also gives 87.5 % — both are exact. The tie-break is a
policy choice, not a hardware requirement.)

## 3. Common rules

- No `float`; all candidates enumerated in integers with `uint64_t` products.
- Error tolerance: bitrate must match exactly (`clock % (bitrate * N) == 0`) or, if
  no exact candidate exists, within 0.5 % using the exact cross-multiplied test
  `|clock - bitrate * N * brp1| * 200 <= bitrate * N * brp1` (A2 proposes; OQ-13).
  If no candidate meets it → `MDRV_ERR_ARG`.
- `CAN_BTR` can only be written in initialisation mode (`INAK = 1`); `NBTP` only with
  `CCCR.CCE = 1` and `CCCR.INIT = 1` (RM0008 §24.7.7, RM0433 §56.5.7).
- Sample point target comes from `mdrv_can_config_t.sample_point_permille` (A1).
- FDCAN clock: `board_periph_clock_hz(MDRV_PERIPH_CAN, id)` must return `fdcan_ker_ck`
  (mux `FDCANSEL`, see `clock-requirements.md`).
