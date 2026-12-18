/*
 * libc_min.c — minimal freestanding memcpy/memset/memmove/memcmp.
 *
 * The firmware links with -nostdlib (no newlib). GCC may still emit calls to
 * these four functions for struct copies, array zeroing or loop idiom
 * recognition even in freestanding mode, so the library provides them.
 * Only the mem* family is allowed by 05_PROJECT_RULES §5.1; no other libc
 * symbol is defined here.
 */
#include <stddef.h>
#include <stdint.h>

void *memcpy(void *dst, const void *src, size_t n);
void *memset(void *dst, int value, size_t n);
void *memmove(void *dst, const void *src, size_t n);
int memcmp(const void *a, const void *b, size_t n);

void *memcpy(void *dst, const void *src, size_t n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (size_t i = 0U; i < n; i++) {
        d[i] = s[i];
    }
    return dst;
}

void *memset(void *dst, int value, size_t n) {
    uint8_t *d = (uint8_t *)dst;
    uint8_t v = (uint8_t)value;
    for (size_t i = 0U; i < n; i++) {
        d[i] = v;
    }
    return dst;
}

void *memmove(void *dst, const void *src, size_t n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    if (d < s) {
        for (size_t i = 0U; i < n; i++) {
            d[i] = s[i];
        }
    } else if (d > s) {
        for (size_t i = n; i > 0U; i--) {
            d[i - 1U] = s[i - 1U];
        }
    } else {
        /* same buffer: nothing to do */
    }
    return dst;
}

int memcmp(const void *a, const void *b, size_t n) {
    const uint8_t *pa = (const uint8_t *)a;
    const uint8_t *pb = (const uint8_t *)b;
    for (size_t i = 0U; i < n; i++) {
        if (pa[i] != pb[i]) {
            return (pa[i] < pb[i]) ? -1 : 1;
        }
    }
    return 0;
}
