/* irq_uart.c — H7 USART/UART interrupt vector glue (vectors from the CMSIS
 * device header and verified against boards/h743vit6/startup.c: USART1=37,
 * USART2=38, USART3=39, UART4=52, UART5=53, USART6=71, UART7=82, UART8=83).
 * Guarded by MDRV_UART_DEFINE_IRQ_HANDLERS. */
#include "mdrv/caps.h"
#include "uart/uart_port.h"

#if defined(MDRV_UART_DEFINE_IRQ_HANDLERS) && MDRV_UART_DEFINE_IRQ_HANDLERS

void mdrv_uart_irq_handler(mdrv_uart_id_t id);

void USART1_IRQHandler(void);
void USART2_IRQHandler(void);
void USART3_IRQHandler(void);
void UART4_IRQHandler(void);
void UART5_IRQHandler(void);
void USART6_IRQHandler(void);
void UART7_IRQHandler(void);
void UART8_IRQHandler(void);

void USART1_IRQHandler(void) { mdrv_uart_irq_handler(MDRV_UART1); }
void USART2_IRQHandler(void) { mdrv_uart_irq_handler(MDRV_UART2); }
void USART3_IRQHandler(void) { mdrv_uart_irq_handler(MDRV_UART3); }
void UART4_IRQHandler(void) { mdrv_uart_irq_handler(MDRV_UART4); }
void UART5_IRQHandler(void) { mdrv_uart_irq_handler(MDRV_UART5); }
void USART6_IRQHandler(void) { mdrv_uart_irq_handler(MDRV_UART6); }
void UART7_IRQHandler(void) { mdrv_uart_irq_handler(MDRV_UART7); }
void UART8_IRQHandler(void) { mdrv_uart_irq_handler(MDRV_UART8); }

#endif /* MDRV_UART_DEFINE_IRQ_HANDLERS */
