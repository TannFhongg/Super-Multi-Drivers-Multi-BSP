// EXPECT_FAIL: CAN|MDRV_HAS_CAN|error|undeclared|not declared
// STD: c11
// FLAGS: -DMDRV_FAMILY_F4=1 -DMDRV_HAS_CAN=0
// REQUIRE_HEADER: mdrv/caps.h
// REQUIRE_HEADER: mdrv/can.h
#include "mdrv/caps.h"
#include "mdrv/can.h"

int blackpill_can_must_fail(void) {
    return (int)MDRV_CAN1;
}
