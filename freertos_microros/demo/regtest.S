/* void vRegTest( volatile uint32_t *counter, uint32_t seed, uint32_t yield )
 * Fills every register the port saves with a value derived from seed, then checks
 * them forever. counter is incremented per good pass; on corruption the task
 * writes 0xffffffff there and stops. Task stack use: 16 bytes. */
    .globl vRegTest
    .macro FILL r, n
    addi \r, a1, \n
    .endm
    .macro CHECK r, n
    addi t0, a1, \n
    bne  \r, t0, 9f
    .endm
vRegTest:
    addi sp, sp, -16
1:  FILL ra, 1
    FILL t1, 6
    FILL t2, 7
    FILL s0, 8
    FILL s1, 9
    FILL a3, 13
    FILL a4, 14
    FILL a5, 15
    FILL a6, 16
    FILL a7, 17
    FILL s2, 18
    FILL s3, 19
    FILL s4, 20
    FILL s5, 21
    FILL s6, 22
    FILL s7, 23
    FILL s8, 24
    FILL s9, 25
    FILL s10, 26
    FILL s11, 27
    FILL t3, 28
    FILL t4, 29
    FILL t5, 30
    FILL t6, 31
    beqz a2, 2f
    ecall                   /* portYIELD() */
2:  CHECK ra, 1
    CHECK t1, 6
    CHECK t2, 7
    CHECK s0, 8
    CHECK s1, 9
    CHECK a3, 13
    CHECK a4, 14
    CHECK a5, 15
    CHECK a6, 16
    CHECK a7, 17
    CHECK s2, 18
    CHECK s3, 19
    CHECK s4, 20
    CHECK s5, 21
    CHECK s6, 22
    CHECK s7, 23
    CHECK s8, 24
    CHECK s9, 25
    CHECK s10, 26
    CHECK s11, 27
    CHECK t3, 28
    CHECK t4, 29
    CHECK t5, 30
    CHECK t6, 31
    lw   t0, 0(a0)
    addi t0, t0, 1
    sw   t0, 0(a0)
    j    1b
9:  li   t0, -1
    sw   t0, 0(a0)
8:  j    8b
