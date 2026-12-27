/* uint32_t ulProbe( uint32_t delay )
 * Before the scheduler starts: make the FRC interrupt hit an ecall. Correct result: the
 * ecall traps exactly once with mepc = the ecall, the timer traps exactly once, and
 * execution continues after the ecall. Returns 0 if correct, else a bit mask. */
    .globl ulProbe
    .balign 4
ulProbe:
    csrci mstatus, 8
    la    t0, probe_trap
    csrw  mtvec, t0
    li    a2, 0             /* ecall traps */
    li    a3, 0             /* timer traps */
    li    a5, 0             /* error bits */
    li    a4, 0xC000F800
    li    t0, 2
    sw    t0, 16(a4)        /* stop, reset */
    sw    zero, 12(a4)
    sw    a0, 8(a4)
    li    t0, 0x80
    csrw  mie, t0
    csrsi mstatus, 8
    li    t0, 1
    sw    t0, 16(a4)        /* run */
    nop
    nop
probe_ecall:
    ecall
    li    t0, 100           /* let a late timer interrupt arrive */
1:  addi  t0, t0, -1
    bnez  t0, 1b
    csrci mstatus, 8
    csrw  mie, zero
    li    t0, 1
    beq   a2, t0, 2f
    ori   a5, a5, 1
2:  beq   a3, t0, 3f
    ori   a5, a5, 2
3:  sw    zero, 16(a4)
    mv    a0, a5
    ret

    .balign 4
probe_trap:
    csrr  t1, mcause
    bltz  t1, 5f
    addi  a2, a2, 1
    li    t2, 11
    beq   t1, t2, 4f
    ori   a5, a5, 4         /* wrong cause */
4:  csrr  t1, mepc
    la    t2, probe_ecall
    beq   t1, t2, 6f
    ori   a5, a5, 8         /* wrong mepc */
6:  addi  t2, t2, 4
    csrw  mepc, t2
    mret
5:  addi  a3, a3, 1
    li    t2, 1
    sw    t2, 16(a4)        /* running, status cleared, compare far away */
    li    t2, -1
    sw    t2, 12(a4)
    li    t2, 1
    sw    t2, 16(a4)
    mret
