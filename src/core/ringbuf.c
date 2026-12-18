#include "core/ringbuf.h"

#include "core/crit.h"

/*
 * Every state access is bracketed by mdrv_crit_lock()/mdrv_crit_unlock().
 * The hooks are short interrupt-mask operations (core/crit.h); the critical
 * sections here contain only a few memory reads/writes and never wait on
 * hardware. This keeps push/pop/read consistent when a producer runs in an
 * ISR and the consumer in task context.
 */

bool mdrv_ringbuf_init(mdrv_ringbuf_t *rb, uint8_t *buf, size_t size) {
    if ((rb == NULL) || ((buf == NULL) && (size > 0U))) {
        return false;
    }
    mdrv_crit_key_t key = mdrv_crit_lock();
    rb->buf = buf;
    rb->size = size;
    rb->head = 0U;
    rb->tail = 0U;
    rb->count = 0U;
    mdrv_crit_unlock(key);
    return true;
}

void mdrv_ringbuf_reset(mdrv_ringbuf_t *rb) {
    if (rb == NULL) {
        return;
    }
    mdrv_crit_key_t key = mdrv_crit_lock();
    rb->head = 0U;
    rb->tail = 0U;
    rb->count = 0U;
    mdrv_crit_unlock(key);
}

size_t mdrv_ringbuf_count(const mdrv_ringbuf_t *rb) {
    if (rb == NULL) {
        return 0U;
    }
    mdrv_crit_key_t key = mdrv_crit_lock();
    size_t count = rb->count;
    mdrv_crit_unlock(key);
    return count;
}

size_t mdrv_ringbuf_space(const mdrv_ringbuf_t *rb) {
    if (rb == NULL) {
        return 0U;
    }
    mdrv_crit_key_t key = mdrv_crit_lock();
    size_t space = rb->size - rb->count;
    mdrv_crit_unlock(key);
    return space;
}

bool mdrv_ringbuf_is_empty(const mdrv_ringbuf_t *rb) {
    if (rb == NULL) {
        return true;
    }
    return mdrv_ringbuf_count(rb) == 0U;
}

bool mdrv_ringbuf_is_full(const mdrv_ringbuf_t *rb) {
    if (rb == NULL) {
        return true;
    }
    mdrv_crit_key_t key = mdrv_crit_lock();
    bool full = (rb->count == rb->size);
    mdrv_crit_unlock(key);
    return full;
}

bool mdrv_ringbuf_push(mdrv_ringbuf_t *rb, uint8_t byte) {
    if ((rb == NULL) || (rb->buf == NULL) || (rb->size == 0U)) {
        return false;
    }
    bool pushed = false;
    mdrv_crit_key_t key = mdrv_crit_lock();
    if (rb->count < rb->size) {
        rb->buf[rb->head] = byte;
        rb->head++;
        if (rb->head == rb->size) {
            rb->head = 0U;
        }
        rb->count++;
        pushed = true;
    }
    mdrv_crit_unlock(key);
    return pushed;
}

bool mdrv_ringbuf_pop(mdrv_ringbuf_t *rb, uint8_t *out) {
    if ((rb == NULL) || (rb->buf == NULL)) {
        return false;
    }
    bool popped = false;
    mdrv_crit_key_t key = mdrv_crit_lock();
    if (rb->count > 0U) {
        uint8_t byte = rb->buf[rb->tail];
        rb->tail++;
        if (rb->tail == rb->size) {
            rb->tail = 0U;
        }
        rb->count--;
        if (out != NULL) {
            *out = byte;
        }
        popped = true;
    }
    mdrv_crit_unlock(key);
    return popped;
}

size_t mdrv_ringbuf_read(mdrv_ringbuf_t *rb, uint8_t *dst, size_t len) {
    if ((rb == NULL) || (dst == NULL) || (len == 0U)) {
        return 0U;
    }
    size_t copied = 0U;
    while (copied < len) {
        if (!mdrv_ringbuf_pop(rb, &dst[copied])) {
            break;
        }
        copied++;
    }
    return copied;
}
