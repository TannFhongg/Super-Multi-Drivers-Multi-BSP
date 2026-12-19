# Fake Port Infrastructure (`tests/mocks/port/`)

Owned by Agent 3 (Quality).

Contains reusable fake-port primitives (`fake_port_common.{h,c}`) for deterministic
status/fault injection. Per-peripheral link-time fake ports (`fake_dma_port.c`,
`fake_uart_port.c`) match A2's private `src/<periph>/<periph>_port.h` headers and
will be added as soon as A2 commits those contracts on `agent/a2-p1`
(tracked in `docs/requests/REQ-QA-DRV-002.md`).

## Design Rules

- Static link-time substitution: `fake_<periph>_port.c` defines the same
  `mdrv_<periph>_port_*` symbols as the production family backend (no vtable).
- Scripted deterministic outcomes via `mdrv_fake_status_queue_t` (no `sleep`).
- Explicit ISR context simulation via `mdrv_test_isr_enter()` / `mdrv_test_isr_exit()`.
