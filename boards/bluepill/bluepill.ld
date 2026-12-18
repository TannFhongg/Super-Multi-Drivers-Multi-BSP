/*
 * bluepill.ld — STM32F103C8T6 (BluePill) linker script.
 *
 * Flash: 64 KB at 0x08000000 by default (RM0008 §3.3.3 memory map; many
 * boards carry a 128 KB clone). Override with -Wl,--defsym=__flash_kb=128 or
 * the CMake option MDRV_FLASH_KB.
 * RAM:   20 KB at 0x20000000 (RM0008 Table 2 / DS5319).
 *
 * Sections:
 *   .isr_vector  vector table at flash base (VTOR = 0x08000000)
 *   .text/.rodata code and constants in flash
 *   .data        initialised data (LMA in flash, VMA in RAM)
 *   .bss         zero-initialised data in RAM
 *   .dma_buffer  32-byte aligned DMA buffers (NOLOAD) in RAM
 */

__flash_kb = DEFINED(__flash_kb) ? __flash_kb : 64;

MEMORY
{
  FLASH (rx)  : ORIGIN = 0x08000000, LENGTH = __flash_kb * 1024
  RAM   (xrw) : ORIGIN = 0x20000000, LENGTH = 20K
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

  /* Stack space is whatever remains between the end of .bss/.dma_buffer and _estack. */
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
