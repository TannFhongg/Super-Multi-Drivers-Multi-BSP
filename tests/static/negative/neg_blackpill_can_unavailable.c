// EXPECT_FAIL: 'MDRV_CAN1'\s+(?:undeclared|was\s+not\s+declared)|use\s+of\s+undeclared\s+identifier\s+'MDRV_CAN1'|#error\s+.*\bMDRV_HAS_CAN\b
// EXPECT_IDENT: MDRV_CAN1, MDRV_HAS_CAN
// FORBID_DIAG: unrelated_header_failure|No\s+such\s+file
// POSITIVE_CONTROL: positive/pos_valid_can_f1.c
// FAMILY: f4
// STD: c11
// REQUIRE_HEADER: mdrv/caps.h
// REQUIRE_HEADER: mdrv/can.h
#include "mdrv/caps.h"
#include "mdrv/can.h"

int blackpill_can_must_fail(void);

int blackpill_can_must_fail(void) {
    return (int)MDRV_CAN1;
}
