// EXPECT_FAIL: 'MDRV_UART8'\s+(?:undeclared|was\s+not\s+declared)|use\s+of\s+undeclared\s+identifier\s+'MDRV_UART8'
// EXPECT_IDENT: MDRV_UART8
// FORBID_DIAG: unrelated_header_failure|No\s+such\s+file
// POSITIVE_CONTROL: positive/pos_valid_uart_f1.c
// FAMILY: f1
// STD: c11
// REQUIRE_HEADER: mdrv/caps.h
// REQUIRE_HEADER: mdrv/uart.h
#include "mdrv/caps.h"
#include "mdrv/uart.h"

int invalid_uart_instance_must_fail(void);

int invalid_uart_instance_must_fail(void) {
    /* STM32F103C8 has only USART1-3; UART8 must fail compile */
    return (int)MDRV_UART8;
}
