# ADR-0008 — CAN scope v0.1: classic CAN only; BlackPill N/A

- **Status:** Accepted
- **Accepted by:** P0 integration coordinator, 2026-12-19
- **Date:** 2026-12-18
- **Phase:** P0

## Context

F1 has bxCAN (CAN1, classic 2.0A/B). H7 has FDCAN1/2 (supports CAN FD, but the
API/caps for FD are not yet verified). F411 has no CAN peripheral at all.

## Decision

The P0 review confirmed the classic CAN scope in `02_AGENT_DRIVERS.md` §4.5
against the eight-byte frame in `include/mdrv/can.h` and the generated
capabilities for all three families. This decision fixes the public contract.
Driver behaviour and bus operation require later verification.

- v0.1 API (`include/mdrv/can.h`) covers classic CAN 2.0A/B frames only;
  `MDRV_HAS_CAN_FD = 0` on all families; a future FD frame type needs a new ADR.
- BlackPill: `MDRV_HAS_CAN = 0`, CMake forces `MDRV_ENABLE_CAN=OFF` with a
  status message; using CAN is a compile error (no enumerators) and runtime
  `UNSUPPORTED`.
- `MDRV_CAN_MAX_FILTERS`: F1 14 (bxCAN filter banks on single-CAN medium
  density parts), H7 24 (FDCAN driver budget), F4 0.
- CAN1 on BluePill shares PA11/PA12 and the 512-byte SRAM with USB; USB stays
  disabled in the BSP.

## Consequences

No FD support until verified; CAN examples on BlackPill are not built.
