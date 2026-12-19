#include "fake_port_common.h"

void mdrv_fake_queue_reset(mdrv_fake_status_queue_t *q, int32_t default_status) {
    if (q == NULL) {
        return;
    }
    q->head = 0U;
    q->tail = 0U;
    q->count = 0U;
    q->default_status = default_status;
    for (size_t i = 0U; i < MDRV_FAKE_QUEUE_CAP; i++) {
        q->statuses[i] = default_status;
    }
}

bool mdrv_fake_queue_push(mdrv_fake_status_queue_t *q, int32_t status) {
    if ((q == NULL) || (q->count >= MDRV_FAKE_QUEUE_CAP)) {
        return false;
    }
    q->statuses[q->tail] = status;
    q->tail = (q->tail + 1U) % MDRV_FAKE_QUEUE_CAP;
    q->count++;
    return true;
}

int32_t mdrv_fake_queue_pop(mdrv_fake_status_queue_t *q) {
    if ((q == NULL) || (q->count == 0U)) {
        return (q != NULL) ? q->default_status : -1;
    }
    int32_t val = q->statuses[q->head];
    q->head = (q->head + 1U) % MDRV_FAKE_QUEUE_CAP;
    q->count--;
    return val;
}

size_t mdrv_fake_queue_remaining(const mdrv_fake_status_queue_t *q) {
    if (q == NULL) {
        return 0U;
    }
    return q->count;
}
