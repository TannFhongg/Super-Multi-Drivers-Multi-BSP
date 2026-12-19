/* irq_uart.c - F4 USART interrupt vector glue (IRQn from the CMSIS device
 * header; vectors verified against boards/<board>/startup.c). Each vector forwards
 * the UART instance id to the portable dispatcher. Guarded by
 * MDRV_UART_DEFINE_IRQ_HANDLERS so applications can supply their own. */
#include "mdrv/caps.h"
#include "uart/uart_port.h"

#if defined(MDRV_UART_DEFINE_IRQ_HANDLERS) && MDRV_UART_DEFINE_IRQ_HANDLERS

void mdrv_uart_irq_handler(mdrv_uart_id_t id);

void USART1_IRQHandler(void);
void USART2_IRQHandler(void);
void USART6_IRQHandler(void);

void USART1_IRQHandler(void) { mdrv_uart_irq_handler(MDRV_UART1); }
void USART2_IRQHandler(void) { mdrv_uart_irq_handler(MDRV_UART2); }
void USART6_IRQHandler(void) { mdrv_uart_irq_handler(MDRV_UART6); }

#endif /* MDRV_UART_DEFINE_IRQ_HANDLERS */
