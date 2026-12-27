/* MEM=flash: code and constants run in place from the cs0 flash, data in the cs1 PSRAM.
 * .data and the scratch RAM code are copied out of the flash by start.S.
 * 0xC000F430 (memory map) must stay at its reset value. */
OUTPUT_ARCH(riscv)
ENTRY(_start)
MEMORY
{
    ROM     (rx)  : ORIGIN = 0x00000000, LENGTH = 16M
    RAM     (rwx) : ORIGIN = 0x01000000, LENGTH = 8M
    SCRATCH (rwx) : ORIGIN = 0x03000000, LENGTH = 12K
}
INCLUDE port/sections.ld
