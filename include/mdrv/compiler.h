/**
 * @file mdrv/compiler.h
 * @brief Compiler-abstraction macros shared by all public headers.
 *
 * Public headers only depend on <stdint.h>, <stddef.h> and <stdbool.h>.
 * No CMSIS or family-specific symbol may appear here.
 */
#ifndef MDRV_COMPILER_H
#define MDRV_COMPILER_H

#include <stdint.h>

#ifdef __cplusplus
#define MDRV_EXTERN_C_BEGIN extern "C" {
#define MDRV_EXTERN_C_END }
#else
#define MDRV_EXTERN_C_BEGIN
#define MDRV_EXTERN_C_END
#endif

/** @brief Marks a return value that must not be ignored. */
#if defined(__cplusplus) && (__cplusplus >= 201703L)
#define MDRV_NODISCARD [[nodiscard]]
#elif defined(__GNUC__) || defined(__clang__)
#define MDRV_NODISCARD __attribute__((warn_unused_result))
#else
#define MDRV_NODISCARD
#endif

/** @brief Marks a deprecated API; `msg` tells the caller what to use instead. */
#if defined(__GNUC__) || defined(__clang__)
#define MDRV_DEPRECATED(msg) __attribute__((deprecated(msg)))
#elif defined(_MSC_VER)
#define MDRV_DEPRECATED(msg) __declspec(deprecated(msg))
#else
#define MDRV_DEPRECATED(msg)
#endif

/** @brief Force alignment on a declaration or member (C11/C++17 portable). */
#if defined(__cplusplus)
#define MDRV_ALIGNAS(n) alignas(n)
#else
#define MDRV_ALIGNAS(n) _Alignas(n)
#endif

/** @brief Place an object in a named linker section. */
#if defined(__GNUC__) || defined(__clang__)
#define MDRV_SECTION(name) __attribute__((section(name)))
#define MDRV_USED __attribute__((used))
#define MDRV_WEAK __attribute__((weak))
#define MDRV_INLINE static inline
#else
#define MDRV_SECTION(name)
#define MDRV_USED
#define MDRV_WEAK
#define MDRV_INLINE static
#endif

/**
 * @brief Configurable assertion hook.
 *
 * The library never asserts implicitly: `MDRV_ASSERT` is used only for
 * programming errors that the API contract forbids (NULL handle, bad enum).
 * Define `MDRV_ASSERT(cond)` before including any mdrv header to route it to a
 * project hook. The default is a no-op so that production builds do not pull
 * in `assert()`/stdio; the API boundary always returns `MDRV_ERR_ARG` first.
 */
#ifndef MDRV_ASSERT
#define MDRV_ASSERT(cond) ((void)0)
#endif

/** @brief `true` when a compile-time configuration check is requested. */
#ifndef MDRV_UNUSED
#if defined(__GNUC__) || defined(__clang__)
#define MDRV_UNUSED(x) ((void)(x))
#else
#define MDRV_UNUSED(x) ((void)(x))
#endif
#endif

/**
 * @brief DMA-capable buffer attribute: 32-byte aligned, placed in `.dma_buffer`.
 *
 * On H743 the `.dma_buffer` section is mapped non-cacheable by the MPU in
 * `board_init()`; on F1/F4 the section lives in normal SRAM.
 */
#define MDRV_DMA_BUFFER MDRV_ALIGNAS(32) MDRV_SECTION(".dma_buffer")

/** @brief Handle storage word type (32-bit on every supported target). */
typedef uint32_t mdrv_priv_word_t;

#endif /* MDRV_COMPILER_H */
