/* cache.h — D-cache maintenance by address range for DMA buffers.
 *
 * Cortex-M3 (F1) and Cortex-M4 (F4) have no data cache: every helper is a
 * no-op.  Cortex-M7 (H7) has a 32-byte-line D-cache: clean before a DMA read
 * from memory (TX), invalidate after a DMA write to memory (RX), before the
 * CPU reads the buffer.  Only the D-cache is touched; the I-cache is never
 * modified.
 *
 * On M7 the helpers call CMSIS-Core SCB_CleanDCache_by_Addr() /
 * SCB_InvalidateDCache_by_Addr() / SCB_CleanInvalidateDCache_by_Addr(), which
 * accept any address and length and operate on the covering 32-byte lines.
 *
 * Whole-line ownership rule for H7 invalidation (cache_dcache_invalidate):
 * an invalidate discards the *entire* 32-byte cache line(s) covering
 * [addr, addr + len), including bytes outside the requested range.  The caller
 * must therefore own every cache line touched by the range, i.e. either
 *   - the buffer starts at a 32-byte boundary and its length covers whole
 *     lines (use MDRV_DMA_BUFFER / .dma_buffer, which is 32-byte aligned), or
 *   - any dirty data sharing a boundary line is cleaned before the invalidate
 *     (clean + invalidate, or clean first then invalidate).
 * Invalidating a buffer that shares a line with dirty unrelated data loses
 * those writes.  The host hooks receive the unaligned address/length exactly
 * as passed; the M7 path forwards them unchanged to CMSIS, which rounds down
 * to the line base and up to cover the end byte.
 *
 * Under MDRV_HOST_TEST the M7 path is replaced by test hooks declared below so
 * cache operations can be observed and asserted on the host.  The hook
 * declarations use C linkage so C++17 host tests can include this header
 * directly.
 */
#ifndef MDRV_PORT_COMMON_CACHE_H
#define MDRV_PORT_COMMON_CACHE_H

#include <stddef.h>
#include <stdint.h>

#if !(defined(MDRV_HOST_TEST) && MDRV_HOST_TEST)
#include "mdrv_cmsis.h"
#endif

#if defined(MDRV_HOST_TEST) && MDRV_HOST_TEST
#ifdef __cplusplus
extern "C" {
#endif
void mdrv_host_cache_clean(const void *addr, size_t len);
void mdrv_host_cache_invalidate(const void *addr, size_t len);
void mdrv_host_cache_clean_invalidate(const void *addr, size_t len);
#ifdef __cplusplus
}
#endif
#endif

/* Clean (write back) the D-cache lines covering [addr, addr + len).
 * No-op when len == 0 or addr == NULL. */
static inline void cache_dcache_clean(const void *addr, size_t len)
{
    if ((addr == NULL) || (len == 0U)) {
        return;
    }
#if defined(MDRV_HOST_TEST) && MDRV_HOST_TEST
    mdrv_host_cache_clean(addr, len);
#elif defined(MDRV_FAMILY_H7) && MDRV_FAMILY_H7
    if (len > (size_t)INT32_MAX) {
        len = (size_t)INT32_MAX;
    }
    SCB_CleanDCache_by_Addr((volatile void *)(uintptr_t)addr, (int32_t)len);
#else
    (void)addr;
    (void)len;
#endif
}

/* Invalidate (discard) the D-cache lines covering [addr, addr + len).
 * No-op when len == 0 or addr == NULL. */
static inline void cache_dcache_invalidate(const void *addr, size_t len)
{
    if ((addr == NULL) || (len == 0U)) {
        return;
    }
#if defined(MDRV_HOST_TEST) && MDRV_HOST_TEST
    mdrv_host_cache_invalidate(addr, len);
#elif defined(MDRV_FAMILY_H7) && MDRV_FAMILY_H7
    if (len > (size_t)INT32_MAX) {
        len = (size_t)INT32_MAX;
    }
    SCB_InvalidateDCache_by_Addr((volatile void *)(uintptr_t)addr, (int32_t)len);
#else
    (void)addr;
    (void)len;
#endif
}

/* Clean and invalidate the D-cache lines covering [addr, addr + len).
 * No-op when len == 0 or addr == NULL. */
static inline void cache_dcache_clean_invalidate(const void *addr, size_t len)
{
    if ((addr == NULL) || (len == 0U)) {
        return;
    }
#if defined(MDRV_HOST_TEST) && MDRV_HOST_TEST
    mdrv_host_cache_clean_invalidate(addr, len);
#elif defined(MDRV_FAMILY_H7) && MDRV_FAMILY_H7
    if (len > (size_t)INT32_MAX) {
        len = (size_t)INT32_MAX;
    }
    SCB_CleanInvalidateDCache_by_Addr((volatile void *)(uintptr_t)addr, (int32_t)len);
#else
    (void)addr;
    (void)len;
#endif
}

#endif /* MDRV_PORT_COMMON_CACHE_H */
