/**
 * @file core/ringbuf.h
 * @brief Byte ring buffer with single-producer / single-consumer semantics.
 *
 * Portable (no CMSIS). Producer side is ISR-safe when only one context pushes
 * and one context pops. Capacity is `len` bytes; the full capacity is usable
 * (no slot is wasted).
 */
#ifndef CORE_RINGBUF_H
#define CORE_RINGBUF_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Ring buffer control block; storage is caller-owned. */
typedef struct {
    uint8_t *buf;   /**< Storage of @c size bytes. */
    size_t size;    /**< Capacity in bytes (0 = disabled). */
    size_t head;    /**< Write index (next free slot). */
    size_t tail;    /**< Read index (oldest byte). */
    size_t count;   /**< Number of stored bytes. */
} mdrv_ringbuf_t;

/**
 * @brief Initialise a ring buffer over caller storage.
 *
 * @param rb   Control block.
 * @param buf  Storage; may be NULL only when size == 0.
 * @param size Capacity in bytes.
 * @return `true` on success; `false` if rb is NULL or (buf is NULL && size > 0).
 * @note task-safe, not ISR-safe, reentrant per distinct buffer.
 */
bool mdrv_ringbuf_init(mdrv_ringbuf_t *rb, uint8_t *buf, size_t size);

/** @brief Discard all stored bytes. ISR-safe only when no concurrent push/pop. */
void mdrv_ringbuf_reset(mdrv_ringbuf_t *rb);

/** @brief Stored byte count. ISR-safe, task-safe. */
size_t mdrv_ringbuf_count(const mdrv_ringbuf_t *rb);

/** @brief Free space in bytes. ISR-safe, task-safe. */
size_t mdrv_ringbuf_space(const mdrv_ringbuf_t *rb);

/** @brief `true` when no bytes are stored. ISR-safe, task-safe. */
bool mdrv_ringbuf_is_empty(const mdrv_ringbuf_t *rb);

/** @brief `true` when no free space remains. ISR-safe, task-safe. */
bool mdrv_ringbuf_is_full(const mdrv_ringbuf_t *rb);

/**
 * @brief Push one byte (producer side).
 *
 * @return `true` if stored, `false` if full or buffer invalid.
 * @note ISR-safe with a single producer, task-safe, reentrant per buffer.
 */
bool mdrv_ringbuf_push(mdrv_ringbuf_t *rb, uint8_t byte);

/**
 * @brief Pop one byte (consumer side).
 *
 * @param rb   Control block.
 * @param out  Destination byte; may be NULL to discard.
 * @return `true` if a byte was available, `false` if empty or invalid.
 * @note ISR-safe with a single consumer, task-safe, reentrant per buffer.
 */
bool mdrv_ringbuf_pop(mdrv_ringbuf_t *rb, uint8_t *out);

/**
 * @brief Copy up to @p len bytes out of the ring (consumer side).
 *
 * @param rb   Control block.
 * @param dst  Destination buffer.
 * @param len  Maximum bytes to copy.
 * @return Number of bytes copied.
 * @note task-safe, not ISR-safe with concurrent producer unless protected.
 */
size_t mdrv_ringbuf_read(mdrv_ringbuf_t *rb, uint8_t *dst, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* CORE_RINGBUF_H */
