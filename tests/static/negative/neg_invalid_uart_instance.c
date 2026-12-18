// EXPECT_FAIL: undeclared|not declared|error
// STD: c11
// FLAGS: -DMDRV_FAMILY_F1=1
// REQUIRE_HEADER: mdrv/caps.h
// REQUIRE_HEADER: mdrv/uart.h
#include "mdrv/caps.h"
#include "mdrv/uart.h"

int invalid_uart_instance_must_fail(void) {
    /* STM32F103C8 has only USART1-3; UART7/USART6 must fail compile */
    return (int)MDRV_UART8;
}
