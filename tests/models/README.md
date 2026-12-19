# Protocol Models & Golden Vectors (`tests/models/`)

Owned by Agent 3 (Quality).

## P1 Deliverables

- `gen_uart_vectors.py`: independent Python stdlib generator deriving UART baud/BRR
  and H7 prescaler vectors (RM0008 §27.3.4, RM0383 §19.3.4, RM0433 §48.5.7/§48.8.14)
  and DMA conflict vectors (RM0008 Table 78, RM0383 Tables 27/28, RM0433 Table 124).
  Supports `--write` and `--check` (verified in `tests/unit/tools/test_gen_uart_vectors.py`).
- `vectors/uart_baud_vectors.{json,h}`: 38 UART baud vectors (incl. exact 2% cross-multiply
  rejection, direct F4 `OVER8` rounding `0x00D5`, fraction carry `0x0330`, H7 `PRESC`
  fallbacks, RM0433 worked examples) and 9 DMA channel/stream conflict vectors.
- `mdrv_uart_model.{h,c}`: independent C11 UART timing/conflict/protocol model with
  TX/RX ring wraparound, `PE`/`FE`/`NE`/`ORE`/`IDLE` injection, `OVRDIS`, loopback,
  peer-to-peer connection, mid-transfer abort, and callback-once tracking.
- `test_uart_model.c` & `test_uart_model_cpp17.cpp`: differential vector checks and
  model meta-tests under strict C11 and C++17.
