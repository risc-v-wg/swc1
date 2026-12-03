/*
 * swc1 linker script : Flash (XIP) + scratch RAM only
 *
 *   ROM     0x0000_0000 - 0x00FF_FFFF  CS0 serial flash  (.text / .rodata / .data load image)
 *   SCRATCH 0x0300_0000 - 0x0300_2FFF  scratch RAM 12KB  (.data / .bss / heap / stack)
 *
 *   .data is copied from flash (_data_lma) to scratch RAM by start.s.
 *   heap = from end of .bss up to the stack (all the remaining scratch RAM).
 *   The flash image is xxx.bin / xxx.hex made by cmpl.sh / cmpl2.sh
 *   (write it to flash address 0, e.g. with ../flashwr).
 *   CS0 must be the flash (init_qspicmd strap = 1 : flash read command 6Bh).
 *
 *   usage : ./cmpl.sh  xxx_test.c  link_flash.ld
 *           ./cmpl2.sh xxx_test2.c link_flash.ld
 */
OUTPUT_ARCH( "riscv" )
ENTRY(_start)

MEMORY
{
    ROM     (rx)  : ORIGIN = 0x00000000, LENGTH = 0x01000000
    SCRATCH (rwx) : ORIGIN = 0x03000000, LENGTH = 0x00003000
}

_stack_len     = 0x00000800;    /* 2KB */
_min_heap_size = 0x00000800;    /* 2KB at least (printf uses malloc) */

SECTIONS
{
  .text : {
    KEEP(*(.text.init))
    *start.o(.text)             /* _start must be at 0x0 */
    _text_start = .;
    *(.text .text.*)
    _text_end = .;
  } > ROM

  .rodata : {
    _rodata_start = .;
    *(.rodata .rodata.*)
    *(.srodata .srodata.*)
    . = ALIGN(4);
    PROVIDE_HIDDEN(__preinit_array_start = .);
    KEEP(*(.preinit_array))
    PROVIDE_HIDDEN(__preinit_array_end = .);
    PROVIDE_HIDDEN(__init_array_start = .);
    KEEP(*(SORT(.init_array.*)))
    KEEP(*(.init_array))
    PROVIDE_HIDDEN(__init_array_end = .);
    PROVIDE_HIDDEN(__fini_array_start = .);
    KEEP(*(SORT(.fini_array.*)))
    KEEP(*(.fini_array))
    PROVIDE_HIDDEN(__fini_array_end = .);
    . = ALIGN(4);
    _rodata_end = .;
  } > ROM

  /* initialized data : runs in scratch RAM, load image in flash */
  .data : {
    . = ALIGN(4);
    _data_start = .;
    *(.data .data.*)
    __global_pointer$ = . + 0x800;
    *(.sdata .sdata.*)
    . = ALIGN(4);
    _data_end = .;
  } > SCRATCH AT> ROM
  _data_lma = LOADADDR(.data);

  .bss (NOLOAD) : {
    . = ALIGN(4);
    _bss_start = .;
    *(.sbss .sbss.*)
    *(.bss .bss.*)
    *(COMMON)
    . = ALIGN(4);
    _bss_end = .;
  } > SCRATCH

  .heap (NOLOAD) : {
    . = ALIGN(16);
    PROVIDE(_heap_start = .);
    . = ORIGIN(SCRATCH) + LENGTH(SCRATCH) - _stack_len;
    PROVIDE(_heap_end = .);
  } > SCRATCH

  .stack (NOLOAD) : {
    PROVIDE(_stack_start = .);
    . = . + _stack_len;
    PROVIDE(_stack_end = .);
    stack = . ;
    _stack = . ;
  } > SCRATCH

  _end = .;

  /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}

ASSERT(_heap_end - _heap_start >= _min_heap_size, "scratch RAM overflow : .data + .bss too large")
