#include "mdrv/status.h"

static const char *const k_status_names[MDRV_ERR_COUNT] = {
    "MDRV_OK",
    "MDRV_ERR_ARG",
    "MDRV_ERR_STATE",
    "MDRV_ERR_BUSY",
    "MDRV_ERR_TIMEOUT",
    "MDRV_ERR_UNSUPPORTED",
    "MDRV_ERR_NACK",
    "MDRV_ERR_BUS",
    "MDRV_ERR_OVERRUN",
    "MDRV_ERR_FRAMING",
    "MDRV_ERR_PARITY",
    "MDRV_ERR_DMA",
    "MDRV_ERR_ABORTED",
};

const char *mdrv_status_str(mdrv_status_t s) {
    uint32_t idx = (uint32_t)s;
    if (idx < (uint32_t)MDRV_ERR_COUNT) {
        return k_status_names[idx];
    }
    return "MDRV_ERR_UNKNOWN";
}
