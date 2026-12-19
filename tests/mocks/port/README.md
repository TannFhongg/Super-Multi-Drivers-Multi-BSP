# Fake Port Infrastructure (`tests/mocks/port/`)

Owned by Agent 3 (Quality).

Contains reusable fake-port primitives (`fake_port_common.h/.c`) and per-peripheral
fake port implementations (`fake_dma_port.c`, `fake_uart_port.c`, etc.) added as
A2 freezes each `src/<periph>/<periph>_port.h` contract starting in P1.

## Design Rules

- Static link-time substitution: `fake_<periph>_port.c` defines the same
  `mdrv_<periph>_port_*` symbols as the production family backend (no vtable).
- Scripted deterministic outcomes via `mdrv_fake_status_queue_t` (no `sleep`).
- Explicit ISR context simulation via `mdrv_test_isr_enter()` / `mdrv_test_isr_exit()`.
