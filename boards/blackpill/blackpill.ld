/*
 * blackpill.ld — STM32F411CEU6 (BlackPill, WeAct) linker script.
 *
 * Flash: 512 KB at 0x08000000 (RM0383 §3.3; STM32F411xE).
 * RAM:   128 KB at 0x20000000 (SRAM1; RM0383 §2.2 memory map).
 *
 * Sections:
 *   .isr_vector  vector table at flash base (VTOR = 0x08000000)
 *   .text/.rodata code and constants in flash
 *   .data        initialised data (LMA in flash, VMA in RAM)
 *   .bss         zero-initialised data in RAM
 *   .dma_buffer  32-byte aligned DMA buffers (NOLOAD) in RAM
 */

MEMORY
{
  FLASH (rx)  : ORIGIN = 0x08000000, LENGTH = 512K
  RAM   (xrw) : ORIGIN = 0x20000000, LENGTH = 128K
}

ENTRY(Reset_Handler)

_estack = ORIGIN(RAM) + LENGTH(RAM);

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
  } > RAM AT > FLASH

  .bss (NOLOAD) :
  {
    . = ALIGN(4);
    _sbss = .;
    *(.bss)
    *(.bss*)
    *(COMMON)
    . = ALIGN(4);
    _ebss = .;
  } > RAM

  .dma_buffer (NOLOAD) :
  {
    . = ALIGN(32);
    __dma_buffer_start = .;
    *(.dma_buffer)
    *(.dma_buffer*)
    . = ALIGN(32);
    __dma_buffer_end = .;
  } > RAM

  ._user_stack (NOLOAD) :
  {
    . = ALIGN(8);
    __stack_limit = .;
    . = . + 0x400; /* 1 KB minimum stack check area */
    . = ALIGN(8);
  } > RAM

  /DISCARD/ :
  {
    *(.ARM.exidx*)
    *(.ARM.extab*)
    *(.eh_frame*)
    *(.comment)
  }
}
