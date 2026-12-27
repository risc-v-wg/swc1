/* MEM=ram: everything in the cs0 QSPI PSRAM (loaded with the UART monitor), started at 0. */
OUTPUT_ARCH(riscv)
ENTRY(_start)
MEMORY
{
    MEM     (rwx) : ORIGIN = 0x00000000, LENGTH = 1M
    SCRATCH (rwx) : ORIGIN = 0x03000000, LENGTH = 12K
}
REGION_ALIAS("ROM", MEM)
REGION_ALIAS("RAM", MEM)
INCLUDE port/sections.ld
