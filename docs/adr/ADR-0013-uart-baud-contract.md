# ADR-0013 — UART v1.0 baud-rate contract: OVER16 only and exact 2 % error

- **Status:** Accepted
- **Date:** 2026-12-19
- **Phase:** P1

## Context

A2's hardware notes (`docs/hw/timing-uart.md`, `docs/hw/clock-requirements.md`)
derive the USART v1/v2 divisor arithmetic and leave two decisions open:
OQ-10 (maximum accepted baud error) and OQ-11 (whether the driver may select
OVER8 on F4/H7). The frozen v0.1 `mdrv_uart_config_t` has no oversampling
field. Drivers must reject infeasible clock/baud settings before touching
registers (`MDRV_ERR_ARG`, ADR-0003), and tests must be deterministic.

## Decision

1. **Oversampling**: UART v1.0 always uses 16× oversampling (`OVER8 = 0`) on
   F1, F4 and H7. Hardware OVER8 on F4/H7 is not selected in v1.0; adding it
   needs an explicit API configuration field in a future minor version.
2. **Divisor**: `D = round_nearest(f_CK / baud)` computed with `uint64_t`
   integer arithmetic as specified in `docs/hw/timing-uart.md` (for H7,
   `f_CK` is `usart_ker_ck / prescaler`). `BRR = D` must satisfy
   `0x10 <= BRR <= 0xFFFF` (F1/F4 fractional `USARTDIV >= 1` rule; H7 raw
   `BRR >= 16` rule). Out-of-range values return `MDRV_ERR_ARG`.
3. **Error threshold**: the exact relative error must satisfy
   `|f_CK - baud * D| * 50 <= baud * D` (H7:
   `|usart_ker_ck - baud * prescaler * D| * 50 <= baud * prescaler * D`),
   i.e. error <= 2.000 % without truncation. Otherwise `mdrv_uart_init`
   returns `MDRV_ERR_ARG` before enabling the peripheral or writing BRR.
4. **H7 prescaler selection**: try `PRESCALER` codes 0..11 in order (`/1, /2,
   /4, /6, /8, /10, /12, /16, /32, /64, /128, /256`) and select the first
   divider whose `BRR` is in range and passes the exact error test; if none
   fits return `MDRV_ERR_ARG`.
5. F1/F4/H7 `mdrv_uart_init` docs state the 16× oversampling and 2 % rule.

## Consequences

- Maximum UART baud in v1.0 is `f_CK / 16` (or `usart_ker_ck / (prescaler*16)`).
- A2's golden vectors and `tests/models/` validate the exact arithmetic from
  the RM formulas; A3 coverage includes every range/error branch.
- Existing v0.1 header signatures are unchanged; only Doxygen is clarified.
- Enabling OVER8 later is a compatible minor-version API extension (new
  config field), not a change to this arithmetic contract.

## Alternatives considered

- Accepting `floor(err_permille) <= 20`: rejected (would accept 2.04 % errors).
- Auto-selecting OVER8 at init: rejected (behaviour would differ by clock and
  family without caller visibility; would also diverge from the frozen config).
- Clamping baud to the nearest valid divisor when error exceeds 2 %: rejected
  (silently changes the requested bit rate; ADR-0003 requires `MDRV_ERR_ARG`).
