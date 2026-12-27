#!/usr/bin/env python3
"""Choose what goes into the 12 KB scratch RAM: the sections with the most clocks per byte.
usage: place.py profile(FAST=0) map stack_bytes out.ld   (also writes out_bss.ld)"""
import bisect, os, re, sys
prof, mapf, stack, out = sys.argv[1], sys.argv[2], int(sys.argv[3]), sys.argv[4]
BUDGET = 12288 - stack - 400     # alignment gaps
SKIP = re.compile(r'prvIdleTask|prvCheckTasks|HighWater|TaskCheckFree|vRegTest|prvStat|prvReg|IdleTask|TimerTaskStack|\.text\.(printf|out_)|noinit|probe|vDiag|init$|Init')
FIXED = re.compile(r'freertos_risc_v_(trap|application_interrupt|application_exception|exception|interrupt|mtimer)')   # one asm routine in several sections
secs = []; name = None
for l in open(mapf).read().split('Linker script and memory map')[1].splitlines():
    m = re.match(r'^ (\.\S+)(?:\s+(0x\w+)\s+(0x\w+)\s+(\S.*))?$', l)
    if m and m[2]: secs.append((int(m[2], 16), int(m[3], 16), m[1], m[4])); name = None; continue
    if m: name = m[1]; continue
    m = re.match(r'^\s+(0x\w+)\s+(0x\w+)\s+(\S.*)$', l)
    if m and name: secs.append((int(m[1], 16), int(m[2], 16), name, m[3]))
    name = None
secs = sorted(s for s in secs if s[1] and re.match(r'\.(text|bss|sbss)', s[2]) and s[2] != '.text.init')
adr = [s[0] for s in secs]; clk = [0] * len(secs); total = 0
for l in open(prof):
    f = l.split()
    if f[0] == 'T': total = int(f[1]); continue
    a = int(f[0], 16); i = bisect.bisect_right(adr, a) - 1
    if i >= 0 and a < secs[i][0] + secs[i][1]: clk[i] += int(f[1]) + int(f[2])
def pat(s):
    m = re.match(r'.*/(lib\w+\.a)\((.*)\)$', s[3])
    return '*%s:%s(%s)' % (m[1], m[2], s[2]) if m else '*/%s(%s)' % (os.path.basename(s[3]), s[2])
order = sorted(range(len(secs)), key=lambda i: (not FIXED.search(secs[i][2]), -clk[i] / (secs[i][1] + 2)))
used = gain = 0; code = []; bss = []
for i in order:
    s = secs[i]; size = (s[1] + 3) & ~3
    if SKIP.search(s[2]) or clk[i] < total / 4000 and not FIXED.search(s[2]) or used + size > BUDGET: continue
    used += size; gain += clk[i]; (bss if 'bss' in s[2] else code).append('%-70s /* %5d bytes %4.1f%% */' % (pat(s), s[1], 100 * clk[i] / total))
open(out, 'w').write('/* made by sim/place.py from a FAST=0 profile: clocks per byte, best first */\n' + '\n'.join(code) + '\n')
open(out.replace('.ld', '_bss.ld'), 'w').write('\n'.join(bss) + '\n')
print('%d bytes + %d stack, %.1f%% of the profiled clocks moved' % (used, stack, 100 * gain / total))
