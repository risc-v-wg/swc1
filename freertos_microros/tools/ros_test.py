#!/usr/bin/env python3
"""ROS 2 side test for the swc1 XRCE client. Needs a sourced ROS 2 (for example inside the
micro-ROS agent container, see README.md). usage: ros_test.py [--count 20] [--timeout 3]
Checks that /swc1_count has no gaps and that every /swc1_cmd comes back on /swc1_reply."""
import argparse, random, time
import rclpy
# RAW: the adjusted clocks of WSL2 can run up to 10 % fast
def now(): return time.clock_gettime(time.CLOCK_MONOTONIC_RAW)
from rclpy.qos import QoSProfile
from std_msgs.msg import Int32
a = argparse.ArgumentParser(); a.add_argument('--count', type=int, default=20)
a.add_argument('--timeout', type=float, default=3.0); a.add_argument('--start', type=float, default=20.0)
o = a.parse_args(); rclpy.init(); n = rclpy.create_node('swc1_test')
cnt = []; rep = []
n.create_subscription(Int32, '/swc1_count', lambda m: cnt.append((now(), m.data)), QoSProfile(depth=100))
n.create_subscription(Int32, '/swc1_reply', lambda m: rep.append(m.data), QoSProfile(depth=100))
p = n.create_publisher(Int32, '/swc1_cmd', QoSProfile(depth=10))
def spin(until, end):
    while not until() and now() < end: rclpy.spin_once(n, timeout_sec=0.05)
    return until()
if not spin(lambda: cnt and p.get_subscription_count() > 0, now() + o.start):
    print('FAILED: no /swc1_count from the board'); raise SystemExit(1)
rtt = []; lost = 0
for i in range(o.count):
    v = random.randint(-2**31, 2**31 - 1); rep.clear(); t = now(); p.publish(Int32(data=v))
    if spin(lambda: v in rep, t + o.timeout): rtt.append((now() - t) * 1000)
    else: lost += 1
    spin(lambda: False, now() + random.random() * 0.1)
v = [x for _, x in cnt]; gaps = sum(1 for x, y in zip(v, v[1:]) if y != x + 1)
dt = cnt[-1][0] - cnt[0][0]
print('/swc1_count: %d messages, %.1f per s, gaps %d' % (len(v), (len(v) - 1) / dt if dt else 0, gaps))
print('/swc1_cmd -> /swc1_reply: %d sent, %d lost' % (o.count, lost) + ('  min %.1f avg %.1f max %.1f ms' % (min(rtt), sum(rtt) / len(rtt), max(rtt)) if rtt else ''))
ok = not gaps and not lost; print('PASSED' if ok else 'FAILED'); raise SystemExit(not ok)
