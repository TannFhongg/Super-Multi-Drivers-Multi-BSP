/*
 * h743vit6.ld — STM32H743VIT6 linker script (LQFP100, 2 MB flash, 1 MB SRAM).
 *
 * Memory map (RM0433 Rev 9 §2.3.1 Table 7):
 *   ITCM   0x00000000  64 KB
 *   FLASH  0x08000000  2 MB   (bank 1 + bank 2)
 *   DTCM   0x20000000  128 KB (CPU-only, not reachable by DMA1/DMA2)
 *   AXI    0x24000000  512 KB (D1 domain)
 *   SRAM1  0x30000000  128 KB (D2 domain, DMA-reachable)
 *   SRAM2  0x30020000  128 KB (D2 domain, DMA-reachable)
 *   SRAM3  0x30040000   32 KB (D2 domain, DMA-reachable)
 *   SRAM4  0x38000000   64 KB (D3 domain, BDMA only)
 *
 * Placement:
 *   .text/.rodata/.data LMA -> FLASH
 *   .isr_vector            -> FLASH base (VTOR = 0x08000000)
 *   .data/.bss/stack       -> DTCM (fastest CPU data memory; stack at DTCM top)
 *   .dma_buffer            -> SRAM1 at 0x30000000, 32-byte aligned, NOLOAD;
 *                             mapped non-cacheable by the MPU in board_init()
 *                             (region 0 covers 0x30000000..0x3001FFFF).
 *   The linker exports __dma_buffer_start / __dma_buffer_end so
 *   board_dma_addr_ok() can validate ranges against the actual buffer section.
 */

MEMORY
{
  FLASH   (rx)  : ORIGIN = 0x08000000, LENGTH = 2048K
  DTCM    (xrw) : ORIGIN = 0x20000000, LENGTH = 128K
  SRAM_DMA (xrw): ORIGIN = 0x30000000, LENGTH = 128K
}

ENTRY(Reset_Handler)

_estack = ORIGIN(DTCM) + LENGTH(DTCM);
__dtcm_start = ORIGIN(DTCM);
__dtcm_end = ORIGIN(DTCM) + LENGTH(DTCM);

SECTIONS
{
  .isr_vector :
  {
    . = ALIGN(4);
    KEEP(*(.isr_vector))
    . = ALIGN(4);
  } > FLASH

  .text :
  {
    . = ALIGN(4);
    *(.text)
    *(.text*)
    *(.rodata)
    *(.rodata*)
    . = ALIGN(4);
  } > FLASH

  _sidata = LOADADDR(.data);

  .data :
  {
    . = ALIGN(4);
    _sdata = .;
    *(.data)
    *(.data*)
    . = ALIGN(4);
    _edata = .;
  } > DTCM AT > FLASH

  .bss (NOLOAD) :
  {
    . = ALIGN(4);
    _sbss = .;
    *(.bss)
    *(.bss*)
    *(COMMON)
    . = ALIGN(4);
    _ebss = .;
  } > DTCM

  .dma_buffer (NOLOAD) :
  {
    . = ALIGN(32);
    __dma_buffer_start = .;
    *(.dma_buffer)
    *(.dma_buffer*)
    . = ALIGN(32);
    __dma_buffer_end = .;
  } > SRAM_DMA

  ._user_stack (NOLOAD) :
  {
    . = ALIGN(8);
    __stack_limit = .;
    . = . + 0x400; /* 1 KB minimum stack check area */
    . = ALIGN(8);
  } > DTCM

  /DISCARD/ :
  {
    *(.ARM.exidx*)
    *(.ARM.extab*)
    *(.eh_frame*)
    *(.comment)
  }
}
