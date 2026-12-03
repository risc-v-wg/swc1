/* flash writer : everything in scratch RAM (12KB) */
OUTPUT_ARCH( "riscv" )
ENTRY(_start)

MEMORY
{
    SCRATCH (rwx) : ORIGIN = 0x03000000, LENGTH = 0x00003000
}

_stack_len = 0x00000800;

SECTIONS
{
  .text : {
    *(.text.init)
    *(.text .text.*)
  } > SCRATCH
  .rodata : {
    *(.rodata .rodata.* .srodata .srodata.*)
  } > SCRATCH
  .data : {
    *(.data .data.* .sdata .sdata.*)
  } > SCRATCH
  .bss (NOLOAD) : {
    . = ALIGN(4);
    _bss_start = .;
    *(.sbss .sbss.* .bss .bss.* COMMON)
    . = ALIGN(4);
    _bss_end = .;
  } > SCRATCH
  .stack (NOLOAD) : {
    . = ALIGN(16);
    . = . + _stack_len;
    _stack_top = .;
  } > SCRATCH
  /DISCARD/ : { *(.comment) *(.riscv.attributes) *(.note*) *(.eh_frame*) }
}
