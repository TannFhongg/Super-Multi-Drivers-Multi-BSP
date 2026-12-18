# ADR-0004 — DMA buffer, alignment and cache policy

- **Status:** Accepted
- **Date:** 2026-12-18
- **Phase:** P0

## Context

H743 DMA1/DMA2 cannot reach DTCM/ITCM and the Cortex-M7 D-cache may hold stale
data. F1/F4 have no D-cache. Buffers passed to DMA must be validated without
board knowledge in portable code.

## Decision

- `MDRV_DMA_BUFFER` places a buffer in `.dma_buffer`, 32-byte aligned.
- Linker placement: H743 `.dma_buffer` in D2 SRAM1 at 0x30000000 (128 KB),
  mapped non-cacheable by MPU region 0 in `board_init()`; F1/F4 `.dma_buffer` in
  normal SRAM.
- `board_dma_addr_ok(addr, len)` is the single board rule; `mdrv_dma_buf_check`
  delegates to it: F1/F4 accept any on-chip SRAM range (no alignment rule);
  H743 requires 32-byte alignment and a range inside AXI SRAM
  (0x24000000–0x2407FFFF) or D2 SRAM1/2/3 (0x30000000–0x30047FFF); DTCM, ITCM
  and SRAM4 are rejected for DMA1/DMA2 (RM0433 §2.1.6, Table 7).
- Cache helpers: no-op on F1/F4; on H7 clean before TX DMA, invalidate after RX
  DMA (before CPU reads). Calling them on non-cacheable `.dma_buffer` ranges is
  allowed and harmless. Cache operations are in `src/port/common/cache.h` (A2)
  with host recording hooks.
- One `mdrv_dma_t` per direction; the driver uses the claimed channel as-is and
  never rewrites `channel`/`request` (REQ-DRV-ARCH-001 §3.4).
- DMA buffer check failure returns `MDRV_ERR_ARG` before starting DMA.

## Consequences

- Portable `mdrv_dma_buf_check` is testable on host via `board_dma_addr_ok` or a
  fake board hook.
- H7 users who want cached DMA buffers outside `.dma_buffer` must ensure MPU
  attributes themselves and rely on `mdrv_dma_cache_*`.

## Alternatives considered

- Always invalidate the whole D-cache on RX: rejected (slow, destroys unrelated
  data).
- Requiring `.dma_buffer` for every buffer: rejected (too restrictive; board
  rule is sufficient and testable).
