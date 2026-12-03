#!/bin/bash
# build flashwr for scratch RAM (0x03000000)
#   output: flashwr.elf / flashwr.elf.dump / flashwr.bin / flashwr.hex
#   extra options are passed to gcc (e.g. ./build.sh -DVERIFY=0)
set -e
cd "$(dirname "$0")"

PREFIX=${PREFIX:-riscv32-unknown-elf-}
CFLAGS="-march=rv32i_zicsr -mabi=ilp32 -Os -mno-relax -mstrict-align -ffreestanding -fno-builtin -nostdlib -Wall"

${PREFIX}gcc ${CFLAGS} "$@" -c -o start.o start.s
${PREFIX}gcc ${CFLAGS} "$@" -c -o flashwr.o flashwr.c
${PREFIX}gcc ${CFLAGS} -T flashwr.ld -Wl,--no-relax -Wl,--no-warn-rwx-segments -Wl,-Map=flashwr.map -o flashwr.elf start.o flashwr.o -lgcc
${PREFIX}objdump -D flashwr.elf > flashwr.elf.dump
${PREFIX}objcopy -O binary flashwr.elf flashwr.bin
od -An -tx4 -w4 -v flashwr.bin > flashwr.hex
${PREFIX}size flashwr.elf
