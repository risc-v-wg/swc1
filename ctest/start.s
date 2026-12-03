.option norelax
.globl _start


_start:
        nop ;
        nop ;
        nop ;
        nop ;
	la sp, _stack_end
	la gp, __global_pointer$
    lui ra,0x00000
	la s0, _stack_end

	# copy .data from flash (load address) to RAM : only for link_flash*.ld
	# _data_lma is weak : 0 with link.ld (RAM build) -> skipped
	.weak _data_lma
	lui a0, %hi(_data_lma)
	addi a0, a0, %lo(_data_lma)
	lui a1, %hi(_data_start)
	addi a1, a1, %lo(_data_start)
	lui a2, %hi(_data_end)
	addi a2, a2, %lo(_data_end)
	beqz a0, _skip_data
	beq a0, a1, _skip_data
_loop_data:
	bgeu a1, a2, _skip_data
	lw t0, (a0)
	sw t0, (a1)
	addi a0, a0, 4
	addi a1, a1, 4
	j _loop_data
_skip_data:

	la a0, _bss_start
	la a1, _bss_end
_loop_bss:
	sw zero, (a0)
	addi a0, a0, 4
	bltu a0, a1,  _loop_bss

        j main
        nop ;
        nop ;
        nop ;
