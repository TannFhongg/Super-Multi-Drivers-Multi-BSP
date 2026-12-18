/*
 * @file startup.c
 * @brief Vector table, Reset_Handler and default handlers for bluepill.
 *
 * Vector table layout follows the Armv7-M architecture (PM0214) and the
 * IRQn_Type list of the CMSIS device header stm32f103xb.h.
 * Reset sequence: board_early_init() (H7 supply config) -> copy .data from
 * flash -> zero .bss -> enable FPU (M4/M7) -> set VTOR -> board_init() -> main().
 * Interrupt handlers are weak aliases of Default_Handler; drivers and the BSP
 * override the ones they use. Reserved vector slots are 0.
 */

#include <stdint.h>

#include "mdrv/board.h"
#include "stm32f1xx.h"

extern uint32_t _estack;
extern uint32_t _sidata;
extern uint32_t _sdata;
extern uint32_t _edata;
extern uint32_t _sbss;
extern uint32_t _ebss;

int main(void);
void Reset_Handler(void);
void Default_Handler(void);

/* Core exception handlers (weak aliases; override with a strong definition). */
void NMI_Handler(void) __attribute__((weak, alias("Default_Handler"))); /* Non-maskable interrupt */
void HardFault_Handler(void) __attribute__((weak, alias("Default_Handler"))); /* Hard fault */
void MemManage_Handler(void) __attribute__((weak, alias("Default_Handler"))); /* Memory management fault */
void BusFault_Handler(void) __attribute__((weak, alias("Default_Handler"))); /* Bus fault */
void UsageFault_Handler(void) __attribute__((weak, alias("Default_Handler"))); /* Usage fault */
void SVC_Handler(void) __attribute__((weak, alias("Default_Handler"))); /* Supervisor call */
void DebugMon_Handler(void) __attribute__((weak, alias("Default_Handler"))); /* Debug monitor */
void PendSV_Handler(void) __attribute__((weak, alias("Default_Handler"))); /* Pendable service call */
void SysTick_Handler(void) __attribute__((weak, alias("Default_Handler"))); /* System tick timer */

/* Peripheral interrupt handlers from the CMSIS IRQn_Type list. */
void WWDG_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 0 */
void PVD_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 1 */
void TAMPER_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 2 */
void RTC_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 3 */
void FLASH_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 4 */
void RCC_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 5 */
void EXTI0_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 6 */
void EXTI1_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 7 */
void EXTI2_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 8 */
void EXTI3_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 9 */
void EXTI4_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 10 */
void DMA1_Channel1_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 11 */
void DMA1_Channel2_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 12 */
void DMA1_Channel3_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 13 */
void DMA1_Channel4_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 14 */
void DMA1_Channel5_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 15 */
void DMA1_Channel6_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 16 */
void DMA1_Channel7_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 17 */
void ADC1_2_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 18 */
void USB_HP_CAN1_TX_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 19 */
void USB_LP_CAN1_RX0_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 20 */
void CAN1_RX1_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 21 */
void CAN1_SCE_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 22 */
void EXTI9_5_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 23 */
void TIM1_BRK_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 24 */
void TIM1_UP_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 25 */
void TIM1_TRG_COM_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 26 */
void TIM1_CC_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 27 */
void TIM2_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 28 */
void TIM3_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 29 */
void TIM4_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 30 */
void I2C1_EV_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 31 */
void I2C1_ER_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 32 */
void I2C2_EV_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 33 */
void I2C2_ER_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 34 */
void SPI1_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 35 */
void SPI2_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 36 */
void USART1_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 37 */
void USART2_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 38 */
void USART3_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 39 */
void EXTI15_10_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 40 */
void RTC_Alarm_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 41 */
void USBWakeUp_IRQHandler(void) __attribute__((weak, alias("Default_Handler"))); /* IRQ 42 */

/* Vector table placed at the start of flash (.isr_vector in the linker script). */
__attribute__((section(".isr_vector"), used))
const uint32_t g_mdrv_vectors[16 + 43U] = {
    [0] = (uint32_t)(uintptr_t)&_estack,
    [1] = (uint32_t)(uintptr_t)Reset_Handler,
    [2] = (uint32_t)(uintptr_t)NMI_Handler,
    [3] = (uint32_t)(uintptr_t)HardFault_Handler,
    [4] = (uint32_t)(uintptr_t)MemManage_Handler,
    [5] = (uint32_t)(uintptr_t)BusFault_Handler,
    [6] = (uint32_t)(uintptr_t)UsageFault_Handler,
    [11] = (uint32_t)(uintptr_t)SVC_Handler,
    [12] = (uint32_t)(uintptr_t)DebugMon_Handler,
    [14] = (uint32_t)(uintptr_t)PendSV_Handler,
    [15] = (uint32_t)(uintptr_t)SysTick_Handler,
    [16 + 0] = (uint32_t)(uintptr_t)WWDG_IRQHandler,
    [16 + 1] = (uint32_t)(uintptr_t)PVD_IRQHandler,
    [16 + 2] = (uint32_t)(uintptr_t)TAMPER_IRQHandler,
    [16 + 3] = (uint32_t)(uintptr_t)RTC_IRQHandler,
    [16 + 4] = (uint32_t)(uintptr_t)FLASH_IRQHandler,
    [16 + 5] = (uint32_t)(uintptr_t)RCC_IRQHandler,
    [16 + 6] = (uint32_t)(uintptr_t)EXTI0_IRQHandler,
    [16 + 7] = (uint32_t)(uintptr_t)EXTI1_IRQHandler,
    [16 + 8] = (uint32_t)(uintptr_t)EXTI2_IRQHandler,
    [16 + 9] = (uint32_t)(uintptr_t)EXTI3_IRQHandler,
    [16 + 10] = (uint32_t)(uintptr_t)EXTI4_IRQHandler,
    [16 + 11] = (uint32_t)(uintptr_t)DMA1_Channel1_IRQHandler,
    [16 + 12] = (uint32_t)(uintptr_t)DMA1_Channel2_IRQHandler,
    [16 + 13] = (uint32_t)(uintptr_t)DMA1_Channel3_IRQHandler,
    [16 + 14] = (uint32_t)(uintptr_t)DMA1_Channel4_IRQHandler,
    [16 + 15] = (uint32_t)(uintptr_t)DMA1_Channel5_IRQHandler,
    [16 + 16] = (uint32_t)(uintptr_t)DMA1_Channel6_IRQHandler,
    [16 + 17] = (uint32_t)(uintptr_t)DMA1_Channel7_IRQHandler,
    [16 + 18] = (uint32_t)(uintptr_t)ADC1_2_IRQHandler,
    [16 + 19] = (uint32_t)(uintptr_t)USB_HP_CAN1_TX_IRQHandler,
    [16 + 20] = (uint32_t)(uintptr_t)USB_LP_CAN1_RX0_IRQHandler,
    [16 + 21] = (uint32_t)(uintptr_t)CAN1_RX1_IRQHandler,
    [16 + 22] = (uint32_t)(uintptr_t)CAN1_SCE_IRQHandler,
    [16 + 23] = (uint32_t)(uintptr_t)EXTI9_5_IRQHandler,
    [16 + 24] = (uint32_t)(uintptr_t)TIM1_BRK_IRQHandler,
    [16 + 25] = (uint32_t)(uintptr_t)TIM1_UP_IRQHandler,
    [16 + 26] = (uint32_t)(uintptr_t)TIM1_TRG_COM_IRQHandler,
    [16 + 27] = (uint32_t)(uintptr_t)TIM1_CC_IRQHandler,
    [16 + 28] = (uint32_t)(uintptr_t)TIM2_IRQHandler,
    [16 + 29] = (uint32_t)(uintptr_t)TIM3_IRQHandler,
    [16 + 30] = (uint32_t)(uintptr_t)TIM4_IRQHandler,
    [16 + 31] = (uint32_t)(uintptr_t)I2C1_EV_IRQHandler,
    [16 + 32] = (uint32_t)(uintptr_t)I2C1_ER_IRQHandler,
    [16 + 33] = (uint32_t)(uintptr_t)I2C2_EV_IRQHandler,
    [16 + 34] = (uint32_t)(uintptr_t)I2C2_ER_IRQHandler,
    [16 + 35] = (uint32_t)(uintptr_t)SPI1_IRQHandler,
    [16 + 36] = (uint32_t)(uintptr_t)SPI2_IRQHandler,
    [16 + 37] = (uint32_t)(uintptr_t)USART1_IRQHandler,
    [16 + 38] = (uint32_t)(uintptr_t)USART2_IRQHandler,
    [16 + 39] = (uint32_t)(uintptr_t)USART3_IRQHandler,
    [16 + 40] = (uint32_t)(uintptr_t)EXTI15_10_IRQHandler,
    [16 + 41] = (uint32_t)(uintptr_t)RTC_Alarm_IRQHandler,
    [16 + 42] = (uint32_t)(uintptr_t)USBWakeUp_IRQHandler,
};

/* Default handler for unexpected exceptions and interrupts. */
void Default_Handler(void) {
    for (;;) {
        /* Stay here; attach a debugger to inspect the stacked frame. */
    }
}

/*
 * Reset handler. Runs from flash after reset with interrupts masked.
 * FPU enable sequence for Cortex-M4F/M7: set CPACR/CPACR.CP10..11 = 0b11
 * (PM0214: CPACR register), then DSB/ISB (CMSIS __DSB/__ISB).
 */
void Reset_Handler(void) {
    uint32_t *src = &_sidata;
    uint32_t *dst = &_sdata;

    board_early_init();

    while (dst < &_edata) {
        *dst = *src;
        dst++;
        src++;
    }
    dst = &_sbss;
    while (dst < &_ebss) {
        *dst = 0U;
        dst++;
    }

    SCB->VTOR = 0x08000000UL; /* vector table at flash base */
    __DSB();
    __ISB();

    board_init();

    (void)main();
    for (;;) {
    }
}
