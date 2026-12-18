# Test Strategy & Infrastructure (`mdrv`)

Owned by Agent 3 (Quality). Implements `03_AGENT_QUALITY.md` §5.

## 1. Framework Decision (P0)

**Decision (proposed ADR in `REQ-QA-ARCH-001`)**: Use a custom, zero-dependency C11 test harness
located in [`tests/support/mdrv_test.h`](../../tests/support/mdrv_test.h) and
[`tests/support/mdrv_test.c`](../../tests/support/mdrv_test.c) integrated with CTest, rather than
vendoring Unity into `third_party/`.

**Rationale**:
- Zero external dependencies or `third_party/` vendoring churn.
- Compiles cleanly with 0 warnings under `-std=c11 -Werror -Wconversion -Wsign-conversion
  -Wstrict-prototypes -Wmissing-prototypes -Wpedantic -Wstack-usage=512` and under C++17.
- Built-in deterministic primitives tailored to `mdrv`:
  - Fixed PRNG seed (`MDRV_TEST_SEED` env var, default `0x4D445256U`).
  - Deterministic fake tick (`mdrv_test_tick_advance_ms`, `mdrv_test_tick_poll_ms`) with zero `sleep()`.
  - Critical-section nesting and underflow tracker (`mdrv_test_crit_enter/exit`).
  - ISR context simulation and callback-once recorder (`mdrv_test_isr_enter/exit`, `mdrv_test_cb_record`).

## 2. Test Pyramid

| Layer | Owner | Location | Purpose |
|---|---|---|---|
| **Unit Portable** | A3 (`core`, `tools`), A2 (`drivers`) | `tests/unit/core/`, `tests/unit/drivers/`, `tests/unit/tools/` | Validation, state machine, error precedence, timeout, abort, ringbuf, timing math via fake ports |
| **Port / Register-Level** | A2 (tests), A3 (shim) | `tests/mocks/regs/`, `tests/unit/drivers/` | Verify register read/write/RMW sequences, flag clearing order, IRQ dispatch via RAM register shim |
| **Static & Negative Compile** | A3 | `tests/static/negative/`, `tests/static/abi/` | Compile-time guarantees (BlackPill CAN disabled, invalid instances, `-Wvla`, pointer safety, ABI layout) |
| **Protocol Models & Golden Vectors** | A3 | `tests/models/` | Independent RM-derived UART/SPI/I2C/CAN models, fault injection (NACK/ORE/FE/ARLO/bus-off), baud/TIMINGR/BTR vectors |
| **Fuzzing** | A3 | `tests/fuzz/` | Deterministic libFuzzer + ASan/UBSan on `ringbuf`, frame codecs, and state machines (P1–P4) |
| **HIL** | A3 (scripts), A2 (scenarios) | `tests/hil/` | Manual/self-hosted hardware validation; never blocks PRs; never marked `HIL-OK` without real logs |

## 3. Fake Ports & Register Shim Architecture

- **Register shim (`tests/mocks/regs/mdrv_reg_shim.{h,c}`)**: intercepts register reads, writes,
  and RMW operations under `MDRV_HOST_TEST=1`, logs ordered sequences up to `MDRV_REG_SHIM_LOG_CAP`,
  and invokes read/write simulation hooks so tests can model peripheral status flags (`TXE`, `RXNE`, `BUSY`, etc.).
- **Fake port queue (`tests/mocks/port/fake_port_common.{h,c}`)**: provides bounded deterministic
  outcome queues (`mdrv_fake_status_queue_t`) for scripted status and fault injection. Per-peripheral
  fakes (`fake_dma_port.c`, `fake_uart_port.c`) will be added in P1 as A2 freezes `*_port.h`.

## 4. Determinism & Reporting Rules

- No wall-clock `sleep()`, no unseeded randomness, no reliance on execution order or CWD.
- Every CTest test defines `TIMEOUT` (30–60 s) to catch hangs deterministically.
- Every assertion prints `file:line`, test name, `seed`, expression, and expected vs actual values.
