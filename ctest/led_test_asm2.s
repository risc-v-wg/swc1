#*
#* My RISC-V RV32I CPU
#*   LED blink (binary counter on GPIO 0-3 and GPO 0-2) + UART "HELLO WORLD!!"  (RV32I only)
#*
#*   relocatable program
#*     - program body is position independent (PC relative only) :
#*       it runs from any 4 byte aligned load address,
#*       e.g. 0x00000000 (flash XIP / CS0) or 0x03000000 (scratch RAM)
#*     - constant data is part of the program body (PC relative access)
#*     - no work area and no stack : registers only
#*
#*   Operation
#*     1. print "HELLO WORLD!!" CR LF  HELLO_CNT times
#*     2. output 0x0, 0x1, ... 0xf, 0x0, ... to GPIO[3:0] forever
#*        (GPIO0 = LSB, 1 = high, STEP clocks for each value)
#*        GPO[2:0] outputs the lower 3 bits of the same value
#*
#*   Build : ./cmpl_asm.sh led_test_asm2        (FPGA)
#*           ./cmpl_asm.sh led_test_asm2 sim    (riscv32-unknown-elf-run :
#*                                               UART part only, then exit)
#*
#* @auther		Yoshiki Kurokawa <yoshiki.k963@gmail.com>
#* @license		https://opensource.org/licenses/MIT     MIT license
#*

	.option norelax
	.equ HELLO_CNT, 10
	.equ STEP,      24000000      # clocks per value (0.5sec at 48MHz)
	.equ UART_OUT,  0xc000fc00    # +0:char +4:status (1:full)
	.equ GPO_BASE,  0xc000fe00    # +0:GPO out value    +0x24:GPO out enable
	                              # +0x10:GPIO out value +0x18:GPIO out enable
	.equ FRC_BASE,  0xc000f800    # +0:val_lo +4:val_hi +0x10:ctrl

	.text
	.globl _start
_start:
#---------------------------------------------------------------
# GPIO[3:0], GPO[2:0] : output 0
#---------------------------------------------------------------
.ifndef SIM
	li   s0, GPO_BASE
	sw   zero, 0x10(s0)       # value first, then enable (no glitch)
	sw   zero, 0(s0)
	li   t0, 0xf
	sw   t0, 0x18(s0)
	lw   t0, 0x24(s0)         # keep [4:3] (tx2/rx2 pins)
	ori  t0, t0, 7
	sw   t0, 0x24(s0)
.endif

#---------------------------------------------------------------
# print "HELLO WORLD!!" HELLO_CNT times
#---------------------------------------------------------------
	li   s1, HELLO_CNT
1:	lla  a0, str_hello
	lla  a1, str_hello_end
	jal  uprint
	addi s1, s1, -1
	bnez s1, 1b

.ifdef SIM
	li   a7, 93               # exit(0)
	li   a0, 0
	ecall
.endif

#---------------------------------------------------------------
# binary counter on GPIO[3:0] and GPO[2:0]
#   timing is made by frc (counts clk), so the speed does not
#   depend on the memory where the program is running
#---------------------------------------------------------------
	li   s0, GPO_BASE
	li   s1, 0                # value
	li   s2, FRC_BASE
	li   s3, STEP
	li   s4, 3                # frc : clear and start
2:	andi t0, s1, 7            # GPO[2:0] : lower 3 bits
	sw   s1, 0x10(s0)
	sw   t0, 0(s0)
	sw   s4, 0x10(s2)
3:	lw   t0, 0(s2)
	bltu t0, s3, 3b
	addi s1, s1, 1
	andi s1, s1, 0xf
	j    2b

#---------------------------------------------------------------
# uprint(a0:start address, a1:end address)   a0 < a1
#---------------------------------------------------------------
uprint:
.ifdef SIM
	sub  a2, a1, a0           # write(1, buf, length)
	mv   a1, a0
	li   a0, 1
	li   a7, 64
	ecall
	ret
.else
	li   t0, UART_OUT
1:	lw   t1, 4(t0)            # wait while uart is full
	andi t1, t1, 1
	bnez t1, 1b
	lbu  t1, 0(a0)
	sw   t1, 0(t0)
	addi a0, a0, 1
	bltu a0, a1, 1b
	ret
.endif

#---------------------------------------------------------------
# constant data
#---------------------------------------------------------------
str_hello:	.ascii "HELLO WORLD!!\r\n"
str_hello_end:
	.align 2
