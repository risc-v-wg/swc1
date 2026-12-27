/* Sections of all builds. link_ram.ld / link_flash.ld define the regions ROM, RAM and SCRATCH. */
__irq_stack_size = 4K;   /* used by main() first, then by interrupts */

SECTIONS
{
    .init : { KEEP(*(.text.init)) } > ROM

    /* Trap path. Only non-empty in scratch RAM with FAST=1. */
    .fast : ALIGN(256)
    {
        __fast_start = .;
        INCLUDE fast.ld
        . = ALIGN(4);
        __fast_end = .;
    } > SCRATCH AT> ROM
    __fast_load = LOADADDR(.fast);

    /* Data in scratch RAM: zeroed variables, then .noinit.fast (task stacks) */
    .fastbss (NOLOAD) : ALIGN(16)
    {
        __fastbss_start = .;
        INCLUDE fastbss.ld
        . = ALIGN(4);
        __fastbss_end = .;
        INCLUDE fastnoinit.ld
    } > SCRATCH

    .text   : ALIGN(256) { *(.text .text.*) } > ROM
    .rodata : ALIGN(4) { *(.rodata .rodata.* .srodata .srodata.*) } > ROM
    .data   : ALIGN(4)
    {
        __data_start = .;
        *(.data .data.*)
        __global_pointer$ = . + 0x800;
        *(.sdata .sdata.*)
        . = ALIGN(4);
        __data_end = .;
    } > RAM AT> ROM
    __data_load = LOADADDR(.data);     /* == __data_start in the RAM build */
    .bss (NOLOAD) : ALIGN(4)
    {
        __bss_start = .;
        *(.sbss .sbss.* .bss .bss.* COMMON)
        . = ALIGN(4);
        __bss_end = .;
    } > RAM
    .noinit (NOLOAD) : ALIGN(16) { *(.noinit .noinit.*) } > RAM
    .stack (NOLOAD) : ALIGN(16)
    {
        . += __irq_stack_size;
        __freertos_irq_stack_top = .;
    } > RAM
}
__ram_start = ORIGIN(RAM);
__ram_end = ORIGIN(RAM) + LENGTH(RAM);
