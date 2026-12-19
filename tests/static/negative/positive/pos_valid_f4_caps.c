// FAMILY: f4
// STD: c11
#include "mdrv/caps.h"
#include "mdrv/uart.h"

_Static_assert(MDRV_HAS_CAN == 0, "F4 BlackPill must set MDRV_HAS_CAN == 0");

int valid_f4_caps_must_compile(void);

int valid_f4_caps_must_compile(void) {
    return (int)MDRV_UART1;
}
