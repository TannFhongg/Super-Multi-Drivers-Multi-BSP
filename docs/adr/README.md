# Architecture Decision Records (MADR)

| ADR | Title | Status |
|---|---|---|
| [ADR-0001](ADR-0001-handle-layout.md) | Caller-owned opaque handle layout | Accepted |
| [ADR-0002](ADR-0002-build-time-binding.md) | Build-time binding to family/IP backends (no vtable) | Accepted |
| [ADR-0003](ADR-0003-error-model-and-api-semantics.md) | Single error model and API semantic contract | Accepted |
| [ADR-0004](ADR-0004-dma-buffer-cache-policy.md) | DMA buffer, alignment and cache policy | Accepted |
| [ADR-0005](ADR-0005-bus-device-split.md) | Bus/device split for SPI and I2C | Accepted |
| [ADR-0006](ADR-0006-platform-hooks.md) | RTOS-agnostic platform hooks (critical section, tick) | Accepted |
| [ADR-0007](ADR-0007-generated-caps.md) | Per-family generated `mdrv/caps.h`, no generic header | Accepted |
| [ADR-0008](ADR-0008-can-scope-v01.md) | CAN scope v0.1: classic CAN only; BlackPill N/A | Accepted |
| [ADR-0009](ADR-0009-quality-tooling.md) | Host test framework, thresholds and analysis scope | Accepted |
| [ADR-0010](ADR-0010-board-identity-assumptions.md) | Board identity and HSE/LED assumptions | Proposed |
| [ADR-0011](ADR-0011-h7-kernel-clocks.md) | H743 kernel clock selection defaults | Accepted |

Template: Title / Status (Proposed | Accepted | Rejected | Superseded) / Date /
Deciders / Phase / Context / Decision / Consequences / Alternatives considered.
Changing an Accepted decision requires a new ADR that supersedes it.
