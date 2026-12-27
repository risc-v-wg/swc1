#!/usr/bin/env python3
"""UDP echo test for swc1: loss, data comparison and round trip time per size.
usage: udp_test.py [--ip 192.168.0.221] [--port 7777] [--count 30] [--sizes 1,16,...]"""
import argparse, os, socket, struct, time
a = argparse.ArgumentParser()
a.add_argument('--ip', default='192.168.0.221'); a.add_argument('--port', type=int, default=7777)
a.add_argument('--count', type=int, default=30); a.add_argument('--timeout', type=float, default=2.0)
a.add_argument('--sizes', default='8,64,256,512,1024,1472')
o = a.parse_args()
s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); s.connect((o.ip, o.port))
bad_total = 0; seq = 0
print(' size  sent  lost   bad   min ms   avg ms   max ms')
for n in map(int, o.sizes.split(',')):
    n = max(n, 4); rtt = []; lost = bad = 0
    for _ in range(o.count):
        seq += 1; d = struct.pack('>I', seq) + os.urandom(n - 4)
        t = time.perf_counter(); end = t + o.timeout; ok = False
        try:
            s.send(d)
            while (left := end - time.perf_counter()) > 0:
                s.settimeout(left); r = s.recv(2048)
                if r == d: ok = True; break
                if r[:4] == d[:4]: bad += 1; ok = None; break   # damaged; other sequence = late reply
        except socket.timeout: pass
        except OSError as e: print('  ', e); time.sleep(0.2)
        if ok: rtt.append((time.perf_counter() - t) * 1000)
        elif ok is False: lost += 1
    v = (min(rtt), sum(rtt) / len(rtt), max(rtt)) if rtt else (0, 0, 0)
    print('%5d %5d %5d %5d %8.1f %8.1f %8.1f' % ((n, o.count, lost, bad) + v)); bad_total += lost + bad
print('PASSED' if not bad_total else 'FAILED: %d lost or damaged' % bad_total)
raise SystemExit(bool(bad_total))
