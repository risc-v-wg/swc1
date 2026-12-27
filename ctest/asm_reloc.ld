/*
 * linker script for relocatable asm tests
 *   (det_test_asm2.s / fourie_test_asm2.s / pi_test_asm2.s)
 *   (det_test_asm3.s / fourie_test_asm3.s / pi_test_asm3.s : with self loader)
 *
 *   TEXT  link address 0x0000_0000 : program body + constant data
 *         position independent (PC relative only) : may be loaded anywhere
 *         (0x0000_0000 flash/CS0, 0x0300_0000 scratch RAM ...)
 *   DATA  scratch RAM only (0x0300_0000 - 0x0300_2FFF, 12KB)
 *         .bss starts at 0x0300_0000 + size of TEXT, so the program body
 *         can also be loaded at 0x0300_0000 without overlapping the data.
 *         stack : top of scratch RAM (0x0300_3000), _stack_len bytes reserved
 */
OUTPUT_ARCH( "riscv" )
ENTRY(_start)

MEMORY
{
    TEXT    (rx) : ORIGIN = 0x00000000, LENGTH = 12K
    SCRATCH (rw) : ORIGIN = 0x03000000, LENGTH = 12K
}

/* default 1KB, a program may define its own _stack_len */
_stack_len = DEFINED(_stack_len) ? _stack_len : 0x400;

SECTIONS
{
  .text : {
    *(.text)
    *(.rodata .rodata.*)
  } > TEXT
  .bss ALIGN(ORIGIN(SCRATCH) + SIZEOF(.text), 16) (NOLOAD) : {
    _bss_start = .;
    *(.bss)
    _bss_end = .;
  } > SCRATCH
  _end = .;
  _stack_end = ORIGIN(SCRATCH) + LENGTH(SCRATCH);
  ASSERT(_end + _stack_len <= _stack_end, "code + work + stack exceeds scratch RAM 12KB")
}
