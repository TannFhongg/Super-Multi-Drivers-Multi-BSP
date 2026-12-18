# Timing — CAN bit timing (bxCAN BTR, FDCAN NBTP)

Sources: RM0008 Rev 21 §24.7.7 (Figure 234), §24.9.2 (`CAN_BTR`); RM0433 Rev 9 §56.4.2
(bit timing), §56.5.7 (`FDCAN_NBTP`), §56.5.3 (`FDCAN_DBTP`).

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

`BRP[9:0]` = 0..1023 (`stm32f103xb.h` `CAN_BTR_BRP_Pos` = 0, 10 bits), `TS1` bits
19:16, `TS2` bits 22:20, `SJW` bits 25:24, `LBKM`(30), `SILM`(31).

### Selection rule (integer)

Inputs: `PCLK1` (APB1, Hz), `bitrate` (bit/s), `sample_point_permille` (target SP,
e.g. 875).

1. `N = TS1 + TS2 + 3` must be in `4..24` (`TS1` 0..15, `TS2` 0..7 → N 3..25? — min
   TS1=0, TS2=0 gives N=3; RM0008 §24.7.7 says BS1 1..16 tq and BS2 1..8 tq, so N in
   `1 + 1 + 1 = 3` .. `1 + 16 + 8 = 25`; note the standard requires >= 8 tq? — A2
   proposes N in `8..25` for a valid CAN bit time, see OQ-13).
2. `div = PCLK1 / (bitrate * N)` must be an integer `BRP + 1` in `1..1024` for some
   `N`; i.e. iterate `N` from 8 to 25, compute `brp1 = PCLK1 / (bitrate * N)`
   (integer, require `PCLK1 % (bitrate * N) == 0` or allow rounding and measure the
   error), keep `brp1 <= 1024`.
3. For each candidate `(N, brp1)`, pick `TS2` such that sample point is closest to the
   target: `SP = (N - TS2) / N`? — `SP = (1 + (TS1+1)) / N = (N - TS2 - 1) / N`? Let's
   derive: `N = TS1 + TS2 + 3`; `SP_ticks = 1 + (TS1 + 1) = TS1 + 2`; `TS1 = N - TS2 -
   3` → `SP_ticks = N - TS2 - 1`. So `TS2 = N - 1 - round(N * sp_permille / 1000)`.
   Require `0 <= TS2 <= 7` and `0 <= TS1 = N - TS2 - 3 <= 15`.
4. Choose the candidate with the smallest `|SP - target|`, then the smallest error
   `|actual_bitrate - bitrate|`, then the largest `N` (more resolution). If no
   candidate exists → `MDRV_ERR_ARG` (infeasible timing for the clock/bitrate).
5. `SJW = min(4, TS2 + 1) - 1`? — SJW must be `<= TS2 + 1` and `<= 4`; A2 proposes
   `SJW_field = 0` (1 tq) or `min(TS2, 3)`; pick `SJW = min(3, TS2)` (value 0..3 →
   1..4 tq, never larger than BS2). Document the choice.

### Worked examples (bxCAN, PCLK1 = 36 MHz on BluePill)

The rule `PCLK1 % (bitrate * N) == 0` is used to build exact candidates; where the exact
rule leaves no candidate near the requested sample point, the 0.5 % fallback applies.

| bitrate | N | BRP+1 | BRP | TS1 | TS2 | SP | actual | error |
|---|---|---|---|---|---|---|---|---|
| 500 kbit/s | 8 | 9 | 8 | 5 | 0 | 7/8 = 87.5 % | 500 000 | 0 % |
| 125 kbit/s | 16 | 18 | 17 | 12 | 1 | 14/16 = 87.5 % | 125 000 | 0 % |
| 250 kbit/s | 16 | 9 | 8 | 12 | 1 | 14/16 = 87.5 % | 250 000 | 0 % |
| 1 Mbit/s | 18 | 2 | 1 | 14 | 1 | 16/18 = 88.9 % | 1 000 000 | 0 % |

With PCLK1 = 36 MHz and the exact-division rule, 500 kbit/s at 87.5 % SP is reachable
with N = 8 (BRP+1 = 9, TS1 = 5, TS2 = 0), and 1 Mbit/s is closest at N = 18
(SP 88.9 %). Note N = 8 is at the lower edge of the proposed valid range; whether the
driver accepts N < 8 is OQ-13. Exact vectors will come from A3's model in P3.

## 2. FDCAN — H7 `can_fdcan.c` (RM0433 §56.5.7)

```
t_q = (NBRP + 1) / f_fdcan_ker_ck
bit_time = (NTSEG1 + NTSEG2 + 3) * t_q      (RM0433 §56.5.7: "4 to 81 tq")
NTSEG1[7:0] = 0..255 (1..256 tq), NTSEG2[6:0] = 0..127 (1..128 tq)
NSJW[6:0] = 0..127, t_SJW = (NSJW + 1) * t_q, must be smaller than NTSEG2
NBRP[8:0] = 0..511 (divide by 1..512)
```

`BaudRate = f_fdcan_ker_ck / ((NBRP + 1) * (NTSEG1 + NTSEG2 + 3))`,
`sample_point = (1 + NTSEG1 + 1) / (NTSEG1 + NTSEG2 + 3)`.

Reset value `NBTP = 0x0600 0A03` gives 500 kbit/s at 8 MHz (NBRP=0, NTSEG1=10,
NTSEG2=3 → N = 16, 8 MHz / 16 = 500 kbit/s).

Selection: same integer search as bxCAN with `N = NTSEG1 + NTSEG2 + 3` in `4..81`
(RM0433 §56.5.7), `NBRP+1` in `1..512`, `NTSEG1 <= 255`, `NTSEG2 <= 127`,
`NSJW = min(NTSEG2, 3)` (or up to 127 but must be `< NTSEG2`).

### Worked example (FDCAN, `fdcan_ker_ck` = 8 MHz reset example, and 48 MHz)

| kernel clock | bitrate | N | NBRP | NTSEG1 | NTSEG2 | SP | note |
|---|---|---|---|---|---|---|---|
| 8 MHz | 500 kbit/s | 16 | 0 | 10 | 3 | 12/16 = 75 % | RM0433 reset value `NBTP = 0x0600 0A03` |
| 8 MHz | 500 kbit/s | 16 | 0 | 12 | 1 | 14/16 = 87.5 % | target 87.5 % SP |
| 48 MHz | 500 kbit/s | 16 | 5 | 12 | 1 | 14/16 = 87.5 % | `48e6/(500e3*16) = 6` |
| 48 MHz | 1 Mbit/s | 16 | 2 | 12 | 1 | 14/16 = 87.5 % | `48e6/(1e6*16) = 3` |

## 3. Common rules

- No `float`; all candidates enumerated in integers with `uint64_t` products.
- Error tolerance: bitrate must match exactly (`PCLK1 % (bitrate * N) == 0`) or within
  0.5 % (A2 proposes exact integer division preferred, then `<= 0.5 %`; OQ-13). If no
  candidate meets it → `MDRV_ERR_ARG`.
- `CAN_BTR` can only be written in initialisation mode (`INAK = 1`); `NBTP` only with
  `CCCR.CCE = 1` and `CCCR.INIT = 1` (RM0008 §24.7.7, RM0433 §56.5.7).
- Sample point target comes from `mdrv_can_config_t.sample_point_permille` (A1).
- FDCAN clock: `board_periph_clock_hz(MDRV_PERIPH_CAN, id)` must return `fdcan_ker_ck`
  (mux `FDCANSEL`, see `clock-requirements.md`).
