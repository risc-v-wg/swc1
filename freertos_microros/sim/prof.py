#!/usr/bin/env python3
"""Clocks per function and per data object. usage: prof.py profile elf [lines]"""
import bisect, subprocess, sys
n = int(sys.argv[3]) if len(sys.argv) > 3 else 30
nm = subprocess.run(['/opt/riscv32i/bin/riscv32-unknown-elf-nm', '-nS', sys.argv[2]], capture_output=True, text=True).stdout
syms = sorted((int(a, 16), int(s, 16), x) for a, s, _, x in (l.split() for l in nm.splitlines() if len(l.split()) == 4))
adr = [s[0] for s in syms]; code = {}; data = {}
def name(a):
    i = bisect.bisect_right(adr, a) - 1
    if i >= 0 and a < syms[i][0] + max(syms[i][1], 4): return syms[i]
    return (a & ~255, 256, '? 0x%x' % (a & ~255))
for l in open(sys.argv[1]):
    f = l.split()
    if f[0] == 'T': total, io, fetch, msgs = map(int, f[1:]); continue
    a = int(f[0], 16); k = name(a)
    if k[2] == 'ucHeap': k = (a & ~127, 128, 'heap 0x%x' % (a & ~127))
    if int(f[1]): code[k] = code.get(k, 0) + int(f[1])
    if int(f[2]): data[k] = data.get(k, 0) + int(f[2])
print('total %d clk, %d instructions, %d messages; data memory %.1f%%, I/O %.1f%%' % (total, fetch, msgs, 100 * sum(data.values()) / total, 100 * io / total))
for t, d in (('code (without its data accesses)', code), ('data', data)):
    print(t)
    for k, v in sorted(d.items(), key=lambda x: -x[1])[:n]: print('  %5.1f%% %9d  %08x %5d %s%s' % (100 * v / total, v, k[0], k[1], k[2], '  [scratch]' if k[0] >> 24 == 3 else ''))
