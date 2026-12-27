/* Reset entry (address 0) for swc1 */
    .section .text.init, "ax"
    .globl _start
_start:
    csrci mstatus, 8
    csrw  mie, zero
    .option push
    .option norelax
    la    gp, __global_pointer$
    .option pop
    la    sp, __freertos_irq_stack_top

    /* Copy the optional scratch RAM code (FAST=1) */
    la    a0, __fast_load
    la    a1, __fast_start
    la    a2, __fast_end
    j     2f
1:  lw    t0, 0(a0)
    sw    t0, 0(a1)
    addi  a0, a0, 4
    addi  a1, a1, 4
2:  bltu  a1, a2, 1b

    /* Copy .data from flash to PSRAM (MEM=flash; already in place with MEM=ram) */
    la    a0, __data_load
    la    a1, __data_start
    la    a2, __data_end
    beq   a0, a1, 9f
    j     8f
7:  lw    t0, 0(a0)
    sw    t0, 0(a1)
    addi  a0, a0, 4
    addi  a1, a1, 4
8:  bltu  a1, a2, 7b
9:
    la    a0, __bss_start
    la    a1, __bss_end
    j     4f
3:  sw    zero, 0(a0)
    addi  a0, a0, 4
4:  bltu  a0, a1, 3b

    la    a0, __fastbss_start
    la    a1, __fastbss_end
    j     6f
5:  sw    zero, 0(a0)
    addi  a0, a0, 4
6:  bltu  a0, a1, 5b

    call  main
10: j     10b
