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

### Selection rule (integer)

Inputs: `PCLK1` (APB1, Hz), `bitrate` (bit/s), `sample_point_permille` (target SP,
e.g. 875).

1. **Range of N**: RM0008 §24.7.7 gives BS1 1..16 tq and BS2 1..8 tq, so the register
   fields allow `N = TS1 + TS2 + 3` in `3..25`. The ISO 11898-1 / CiA bit-timing
   recommendation is a minimum of 8 tq per bit; A2 adopts **`N` in `8..25`** for
   v1.0 (OQ-13). `N < 8` candidates are not generated.
2. For each `N` in 8..25: require exact division `PCLK1 % (bitrate * N) == 0`;
   `brp1 = PCLK1 / (bitrate * N)` must be in `1..1024` (`BRP = brp1 - 1`). (The
   0.5 % error fallback in §3 is only used when no exact candidate exists.)
3. For each exact `(N, brp1)`, choose `TS2` such that the sample point is closest to
   the target: `SP_ticks = 1 + (TS1 + 1) = TS1 + 2 = N - TS2 - 1` (since
   `TS1 = N - TS2 - 3`), so `TS2 = N - 1 - round(N * sp_permille / 1000)`. Require
   `0 <= TS2 <= 7` and `0 <= TS1 <= 15`. Alternatively enumerate all `(TS1, TS2)` with
   `TS1 + TS2 = N - 3` and keep those in range.
4. Rank candidates by: smallest `|SP - target|` (in permille), then largest `N`
   (more timing resolution), then smallest `|actual_bitrate - bitrate|`. If no
   candidate exists → `MDRV_ERR_ARG` (infeasible timing for the clock/bitrate).
5. `SJW`: must be `1..4` tq and not larger than BS2 (`t_BS2 = (TS2+1) tq`); A2
   proposes `SJW_field = min(3, TS2)` (i.e. `t_SJW = min(4, TS2+1) tq`), which is
   always `<= TS2 + 1` and within the 2-bit field. Documented, not a bus-critical
   choice.

### Worked examples (bxCAN, PCLK1 = 36 MHz on BluePill)

Exact-division rule, `N` in 8..25, target SP 87.5 %; ranking as in step 4.

| bitrate | N | BRP+1 | BRP | TS1 | TS2 | SP | actual | error |
|---|---|---|---|---|---|---|---|---|
| 500 kbit/s | 8 | 9 | 8 | 5 | 0 | 7/8 = 87.5 % | 500 000 | 0 % |
| 125 kbit/s | 16 | 18 | 17 | 12 | 1 | 14/16 = 87.5 % | 125 000 | 0 % |
| 250 kbit/s | 16 | 9 | 8 | 12 | 1 | 14/16 = 87.5 % | 250 000 | 0 % |
| 1 Mbit/s (SP 87.5 % target) | 18 | 2 | 1 | 14 | 1 | 16/18 = 88.9 % | 1 000 000 | 0 % |
| 1 Mbit/s (SP 75 % target) | 12 | 3 | 2 | 7 | 2 | 9/12 = 75.0 % | 1 000 000 | 0 % |

At 36 MHz / 1 Mbit/s an exact 87.5 % sample point is not reachable with N in 8..25:
N = 8 would need `TS1 + TS2 = 5`; `TS1 = 4, TS2 = 1` gives SP = 6/8 = 75 %, and
`TS1 = 5, TS2 = 0` gives 7/8 = 87.5 %, but `BRP + 1 = 36e6 / (1e6 * 8) = 4.5` is not
an integer. The closest exact candidates are N = 18 and N = 9 (both SP 88.9 %); the
ranking picks N = 18 (larger N on equal SP). Exact vectors will come from A3's model
in P3.

## 2. FDCAN — H7 `can_fdcan.c` (RM0433 §56.5.7 p. 2526)

```
t_q = (NBRP + 1) / f_fdcan_ker_ck
bit_time = (NTSEG1 + NTSEG2 + 3) * t_q      (RM0433 §56.5.7: "4 to 81 tq")
NTSEG1[7:0] = 0..255 (tBS1 = (NTSEG1 + 1) * tq)
NTSEG2[6:0] = 0..127 (tBS2 = (NTSEG2 + 1) * tq)
NSJW[6:0] = 0..127, t_SJW = (NSJW + 1) * tq, "must be smaller than NTSEG2"
NBRP[8:0] = 0..511 (tq = (NBRP + 1) / f_fdcan_ker_ck)
```

Note: RM0433 §56.5.7 text says "valid values 0 to 127 ... tSJW = (NSJW + 1) x tq"
and "must be smaller than NTSEG2" (i.e. `NSJW + 1 <= NTSEG2` in functional tq, so
`NSJW <= NTSEG2 - 1`; the register field itself is 7 bits). The §56.4.2 functional
text says BS1 is 1..16 tq and BS2 1..8 tq, which contradicts the register field
ranges (NTSEG1 0..255, NTSEG2 0..127); the register description (§56.5.7) is the
authoritative field range and the reset value `NBTP = 0x0600 0A03` uses NTSEG1 = 10,
NTSEG2 = 3 → N = 16 (within both). OQ-13 records this discrepancy; the driver uses
the register-field ranges (N in 4..81, NTSEG1 0..255, NTSEG2 0..127).

```
BaudRate = f_fdcan_ker_ck / ((NBRP + 1) * (NTSEG1 + NTSEG2 + 3))
sample_point = (1 + NTSEG1 + 1) / (NTSEG1 + NTSEG2 + 3) = (NTSEG1 + 2) / N
```

Reset value `NBTP = 0x0600 0A03`: `NSJW = 0x03`, `NBRP = 0`, `NTSEG1 = 0x0A` (10),
`NTSEG2 = 0x03` (3) → N = 16, SP = 12/16 = 75 %, 8 MHz / 16 = 500 kbit/s (RM0433
§56.5.7 note).

Selection: same integer search as bxCAN with `N = NTSEG1 + NTSEG2 + 3` in `4..81`
(RM0433 §56.5.7), `NBRP + 1` in `1..512`, `NTSEG1 <= 255`, `NTSEG2 <= 127`, exact
division preferred; `NSJW = min(NTSEG2 - 1, 3)` (must be `< NTSEG2`, value 0..127).

### Worked examples (FDCAN)

| kernel clock | bitrate | target SP | N | NBRP | NTSEG1 | NTSEG2 | SP | note |
|---|---|---|---|---|---|---|---|---|
| 8 MHz | 500 kbit/s | 75 % | 16 | 0 | 10 | 3 | 12/16 = 75.0 % | RM0433 reset value `NBTP = 0x0600 0A03` |
| 8 MHz | 500 kbit/s | 87.5 % | 16 | 0 | 12 | 1 | 14/16 = 87.5 % | `8e6/(500e3*16) = 1` |
| 48 MHz | 500 kbit/s | 87.5 % | 48 | 1 | 40 | 5 | 42/48 = 87.5 % | `48e6/(500e3*48) = 2` (N = 48 chosen over N = 16, same SP) |
| 48 MHz | 1 Mbit/s | 87.5 % | 48 | 0 | 40 | 5 | 42/48 = 87.5 % | `48e6/(1e6*48) = 1` |

(With the "largest N on equal SP" tie-break, 48 MHz / 500 kbit/s picks N = 48,
NBRP = 1; N = 16, NBRP = 5 also gives 87.5 % — both are exact. The tie-break is a
policy choice, not a hardware requirement.)

## 3. Common rules

- No `float`; all candidates enumerated in integers with `uint64_t` products.
- Error tolerance: bitrate must match exactly (`clock % (bitrate * N) == 0`) or, if
  no exact candidate exists, within 0.5 % (A2 proposes exact integer division
  preferred, then `<= 0.5 %`; OQ-13). If no candidate meets it → `MDRV_ERR_ARG`.
- `CAN_BTR` can only be written in initialisation mode (`INAK = 1`); `NBTP` only with
  `CCCR.CCE = 1` and `CCCR.INIT = 1` (RM0008 §24.7.7, RM0433 §56.5.7).
- Sample point target comes from `mdrv_can_config_t.sample_point_permille` (A1).
- FDCAN clock: `board_periph_clock_hz(MDRV_PERIPH_CAN, id)` must return `fdcan_ker_ck`
  (mux `FDCANSEL`, see `clock-requirements.md`).
