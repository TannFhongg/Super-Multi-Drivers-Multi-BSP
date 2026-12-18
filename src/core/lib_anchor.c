#include <stdint.h>

#include "mdrv/version.h"

/* Anchor translation unit so that the `mdrv` static library always has at
 * least one object; P1+ adds the driver sources to the same target. */
uint32_t mdrv_lib_version_num(void);

uint32_t mdrv_lib_version_num(void) {
    return (uint32_t)MDRV_VERSION_NUM;
}
