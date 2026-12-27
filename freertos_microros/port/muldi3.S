/* 64 bit multiply (libgcc name). micro-ROS multiplies times in ms and s up to ns all the time.
 * Loops over the smaller factor. In assembler because gcc makes a call of __muldi3 out of the
 * shift and add loop. Checked by the self test in demo/main.c. */
    .section .text.__muldi3, "ax"
    .globl __muldi3
__muldi3:
    bltu  a1, a3, 1f            /* smaller factor to a3:a2 */
    bne   a1, a3, 2f
    bgeu  a0, a2, 2f
1:  mv    t0, a2
    mv    t1, a3
    mv    a2, a0
    mv    a3, a1
    j     3f
2:  mv    t0, a0
    mv    t1, a1
3:  li    a0, 0
    li    a1, 0
4:  andi  t2, a2, 1
    beqz  t2, 5f
    add   a0, a0, t0
    sltu  t2, a0, t0
    add   a1, a1, t1
    add   a1, a1, t2
5:  srli  t2, t0, 31
    slli  t0, t0, 1
    slli  t1, t1, 1
    or    t1, t1, t2
    slli  t2, a3, 31
    srli  a2, a2, 1
    or    a2, a2, t2
    srli  a3, a3, 1
    or    t2, a2, a3
    bnez  t2, 4b
    ret
