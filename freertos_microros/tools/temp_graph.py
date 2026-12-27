#!/usr/bin/env python3
"""Live temperature graph in the browser. Needs a sourced ROS 2 (for example inside the
micro-ROS agent container, see README.md); nothing else to install.
usage: temp_graph.py [--topic /swc1/temperature] [--port 8000] [--csv file]
Then open http://localhost:8000/ (also from Windows when this runs in WSL2)."""
import argparse, collections, csv, json, math, os, threading, time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import rclpy
from rclpy.executors import ExternalShutdownException
from rclpy.qos import qos_profile_sensor_data
from sensor_msgs.msg import Temperature

# RAW: the adjusted clocks of WSL2 can run up to 10 % fast. The page gets the age of each reading
# and puts it on the clock of the browser.
def now(): return time.clock_gettime(time.CLOCK_MONOTONIC_RAW)

a = argparse.ArgumentParser()
a.add_argument('--topic', default='/swc1/temperature')
a.add_argument('--port', type=int, default=8000)
a.add_argument('--host', default='127.0.0.1', help='0.0.0.0: other computers can open the page too')
a.add_argument('--csv', help='also append the readings to this file')
o = a.parse_args()
PAGE = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'temp_graph.html')
RUN = '%d-%d' % (os.getpid(), time.time())          # tells the page that the numbering started again
data = collections.deque(maxlen=90000)              # a day at one reading per second
lock = threading.Lock(); count = 0

def on_temp(m):
    global count
    if not math.isfinite(m.temperature): return
    with lock:
        count += 1; data.append((count, now(), m.temperature))
    if out: out.writerow([time.strftime('%Y-%m-%dT%H:%M:%S'), '%.2f' % m.temperature]); f.flush()

class H(BaseHTTPRequestHandler):
    def reply(self, kind, body):
        self.send_response(200); self.send_header('Content-Type', kind)
        self.send_header('Cache-Control', 'no-store'); self.send_header('Content-Length', str(len(body)))
        self.end_headers(); self.wfile.write(body)
    def do_GET(self):
        path, _, q = self.path.partition('?')
        if path == '/': return self.reply('text/html; charset=utf-8', open(PAGE, 'rb').read())
        if path != '/data': return self.send_error(404)
        after = int(q) if q.isdigit() else 0; new = []
        with lock:
            t = now()
            for r in reversed(data):
                if r[0] <= after: break
                new.append([r[0], round(t - r[1], 3), round(r[2], 2)])
        self.reply('application/json', json.dumps({'run': RUN, 'topic': o.topic, 'new': new[::-1]}).encode())
    def log_message(self, *x): pass

out = None
if o.csv: f = open(o.csv, 'a', newline=''); out = csv.writer(f)
try: srv = ThreadingHTTPServer((o.host, o.port), H)
except OSError as e: raise SystemExit('port %d: %s (is another temp_graph.py running? try --port)' % (o.port, e.strerror))
srv.daemon_threads = True
threading.Thread(target=srv.serve_forever, daemon=True).start()
rclpy.init(); n = rclpy.create_node('temp_graph')
n.create_subscription(Temperature, o.topic, on_temp, qos_profile_sensor_data)
print('graph of %s: http://localhost:%d/  (Ctrl-C ends)' % (o.topic, o.port), flush=True)
try: rclpy.spin(n)
except (KeyboardInterrupt, ExternalShutdownException): pass
