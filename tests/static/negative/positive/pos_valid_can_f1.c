// FAMILY: f1
// STD: c11
#include "mdrv/caps.h"
#include "mdrv/can.h"

int bluepill_can_must_compile(void);

int bluepill_can_must_compile(void) {
    return (int)MDRV_CAN1;
}
