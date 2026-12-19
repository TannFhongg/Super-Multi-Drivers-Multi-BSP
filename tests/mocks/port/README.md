# Fake Port Infrastructure (`tests/mocks/port/`)

Owned by Agent 3 (Quality).

Contains reusable fake-port primitives (`fake_port_common.{h,c}`) and link-time
DMA/UART fake ports (`fake_dma_port.{h,c}`, `fake_uart_port.{h,c}`) aligned with
the approved P1 contracts (no `MDRV_EVENT_NONE`, `bool mdrv_dma_port_irq_ack`,
`mdrv_status_t mdrv_dma_port_stop`, byte-API `9N1` rejected as unsupported).

## Files

- `fake_port_common.{h,c}`: bounded `mdrv_fake_status_queue_t` for deterministic
  status/error injection.
- `fake_dma_port.{h,c}`: F1/F4/H7 link-time `mdrv_dma_port_*` fake with route
  table matching `docs/hw/dma-map.md`, `init`/`start`/`stop` status queues,
  stuck-`EN` & stop-delay timeout injection (never clears active on timeout or
  allows reuse), spurious IRQ (`irq_ack == false`), circular non-terminal TC wrap
  vs terminal error, rearm tracking, deterministic `wait_poll` IRQ firing, RX
  fill copy, and `mdrv_host_hooks` cache/NVIC forwarding.
- `fake_uart_port.{h,c}`: F1/F4/H7 link-time `mdrv_uart_port_*` fake with family
  instance validation (F4: `1, 2, 6`), `7N1` (H7 only) and `9N1/9E1/9O1`
  (`false` / `MDRV_ERR_UNSUPPORTED`), v1 `SR->DR` vs v2 `ICR` W1C clear rules,
  loopback, TX stall polls, scripted `wait_poll` IRQ firing, spurious IRQ count,
  and synthetic `DR` vs `RDR`/`TDR` DMA addresses.
- `test_fake_{dma,uart}_port.c` and `test_fake_{dma,uart}_port_cpp17.cpp`:
  strict C11/C++17 self-tests (define test-local `mdrv_{dma,uart}_irq_handler`).

## Integration & Pre-Merge Behavior

- `tests/CMakeLists.txt` exposes `MDRV_DMA_PORT_INCLUDE_DIR` (defaults to
  `src/dma` when `dma_port.h` exists) and `MDRV_UART_PORT_INCLUDE_DIR` (defaults
  to `src/uart` when `uart_port.h` exists).
- When those headers are absent pre-integration, fake DMA/UART targets are
  skipped cleanly with a `STATUS` message so the branch stays buildable.
- Once A2 merges the corrected headers, `tests/CMakeLists.txt` builds
  `mdrv_fake_dma_port_{f1,f4,h7}` and `mdrv_fake_uart_port_{f1,f4,h7}` and
  exposes `mdrv_add_fake_dma_test(target fam ...)` and
  `mdrv_add_fake_uart_test(target fam ...)` for A2's `tests/unit/drivers/CMakeLists.txt`.
- Do not define `mdrv_dma_irq_handler` or `mdrv_uart_irq_handler` inside
  `fake_*_port.c`; in driver tests they come from `src/dma/dma.c` and
  `src/uart/uart.c`.
