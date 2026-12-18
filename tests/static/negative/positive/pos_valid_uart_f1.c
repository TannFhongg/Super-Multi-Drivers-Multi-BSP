// FAMILY: f1
// STD: c11
#include "mdrv/caps.h"
#include "mdrv/uart.h"

int valid_uart_instance_must_compile(void);

int valid_uart_instance_must_compile(void) {
    return (int)MDRV_UART1;
}
