#ifndef MDRV_FAKE_PORT_COMMON_H
#define MDRV_FAKE_PORT_COMMON_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MDRV_FAKE_QUEUE_CAP 32U

typedef struct {
    int32_t statuses[MDRV_FAKE_QUEUE_CAP];
    size_t head;
    size_t tail;
    size_t count;
    int32_t default_status;
} mdrv_fake_status_queue_t;

void mdrv_fake_queue_reset(mdrv_fake_status_queue_t *q, int32_t default_status);
bool mdrv_fake_queue_push(mdrv_fake_status_queue_t *q, int32_t status);
int32_t mdrv_fake_queue_pop(mdrv_fake_status_queue_t *q);
size_t mdrv_fake_queue_remaining(const mdrv_fake_status_queue_t *q);

#ifdef __cplusplus
}
#endif

#endif /* MDRV_FAKE_PORT_COMMON_H */
