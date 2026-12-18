# Timing — SPI serial clock

Sources: RM0008 Rev 21 §25.5.1 (`SPI_CR1.BR[2:0]`), §25.3.5; RM0383 Rev 4 §20.5.1;
RM0433 Rev 9 §50.11.3 (`SPI_CFG1.MBR[2:0]`), §50.4.3–§50.4.4.

## 1. Formula

The SPI peripheral clock is the bus clock of the APB bridge the instance sits on:
SPI1/4/5 on APB2, SPI2/3/6 on APB1/APB4 (see `clock-requirements.md` and
`register-notes.md` §1). On H7 the SPI kernel clock is the mux output (`spi_ker_ck`)
selected by `SPI123SEL`/`SPI45SEL`/`SPI6SEL`; `board_periph_clock_hz(MDRV_PERIPH_SPI,
id)` returns that clock.

```
SCK = f_SPI / 2^(BR + 1)      BR = 0..7  =>  divider = 2, 4, 8, 16, 32, 64, 128, 256
```

Both v1 (`SPI_CR1.BR[2:0]`) and v2 (`SPI_CFG1.MBR[2:0]`) use the same 3-bit encoding
(RM0008 §25.5.1: 000 `/2` … 111 `/256`; RM0433 §50.11.3: 000 `SPI master clock/2` …
111 `SPI master clock/256`).

Selection rule (02 §4.3): choose the **smallest** `BR` (largest clock) such that
`f_SPI / 2^(BR+1) <= max_sck_hz`. If even `BR = 7` (`/256`) is too fast, the requested
clock is infeasible → `MDRV_ERR_ARG` before touching registers (02 §3.4).

## 2. Integer algorithm

```
for br in 0..7:
    if f_SPI <= max_sck_hz * (2 << br):   // f_SPI / 2^(br+1) <= max_sck_hz, no division
        return br
return ERR_ARG
```

No rounding is involved; the achieved SCK is `f_SPI >> (br + 1)` and is guaranteed
`<= max_sck_hz` (may be up to 2× lower than requested — that is the nature of the binary
prescaler).

Inputs: `f_SPI > 0`, `max_sck_hz > 0`; both `uint32_t`, product fits `uint64_t`.

## 3. Worked examples

| Family | f_SPI (Hz) | max_sck_hz | BR | divider | SCK (Hz) |
|---|---|---|---|---|---|
| F1 BluePill | 72 000 000 (PCLK2, SPI1) | 1 000 000 | 6 | 128 | 562 500 |
| F1 BluePill | 72 000 000 (PCLK2, SPI1) | 18 000 000 | 1 | 4 | 18 000 000 |
| F1 BluePill | 36 000 000 (PCLK1, SPI2) | 10 000 000 | 1 | 4 | 9 000 000 |
| F4 BlackPill | 100 000 000 (PCLK2, SPI1) | 50 000 000 | 0 | 2 | 50 000 000 |
| F4 BlackPill | 100 000 000 | 1 000 000 | 6 | 128 | 781 250 |
| H7 | 120 000 000 (spi_ker_ck) | 20 000 000 | 2 | 8 | 15 000 000 |
| H7 | 120 000 000 | 1 000 000 | 6 | 128 | 937 500 |
| F1 | 8 000 000 | 10 000 000 | 0 | 2 | 4 000 000 |
| F1 | 8 000 000 | 20 000 | — | — | `MDRV_ERR_ARG` (8e6/256 = 31 250 > 20 000) |

## 4. Notes

- `BR` must not be changed while communication is ongoing (RM0008 §25.5.1 note).
- On H7, `SPI123SEL` reset value is `pll1_q_ck` (RM0433 §8.7.20), not pclk2 — the clock
  passed to the math function must be the actual `spi_ker_ck` from the BSP.
- `max_sck_hz` in `mdrv_spi_bus_config_t` is the bus ceiling; `mdrv_spi_device_t.max_sck_hz`
  (0 = use bus limit) may lower it per device (A1 `spi.h`). The effective limit is
  `min(bus.max_sck_hz, dev.max_sck_hz)` when the device limit is non-zero; a device
  needing a different prescaler than the bus was initialised with is handled per
  `REQ-DRV-ARCH-001` §2.11 / `open-questions.md` OQ-12.
