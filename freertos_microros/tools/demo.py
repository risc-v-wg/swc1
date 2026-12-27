#!/usr/bin/env python3
"""Runs the PC side of the micro-ROS demos with one command: starts docker, the micro-ROS agent
(container swc1_agent) and, on Windows with WSL2 in NAT mode, the UDP relay; Ctrl-C ends them.
Works with the Windows Python and inside WSL / Linux. Needs only docker (on Windows: in WSL).
  demo.py                  temperature graph in the browser (firmware APP=bme)
  demo.py test             checks /swc1_count, /swc1_cmd, /swc1_reply (APP=uros, xrce)
  demo.py agent            only the agent (and relay)
  demo.py shell            a shell with ROS 2
  demo.py ros2 topic list  any ros2 command
  demo.py stop             stops an agent that was left running
shell, ros2 and test also work in a second window while the demo runs."""
import argparse, os, shlex, subprocess, sys, threading, time, urllib.request, webbrowser
from udp_relay import open_lan, relay

WIN = os.name == 'nt'
HERE = os.path.dirname(os.path.abspath(__file__))
IMAGE = 'microros/micro-ros-agent:jazzy'
ROS = 'source /opt/ros/jazzy/setup.bash; '

p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
p.add_argument('--port', type=int, default=8888, help='UDP port of the agent (AGENT_PORT of the firmware)')
p.add_argument('--web', type=int, default=8000, help='port of the graph')
p.add_argument('--domain', type=int, default=0, help='ROS_DOMAIN_ID')
p.add_argument('--distro', help='WSL distribution that has docker (default: the default one)')
p.add_argument('--no-browser', action='store_true')
p.add_argument('mode', nargs='?', default='graph', choices=['graph', 'test', 'agent', 'shell', 'ros2', 'stop'])
p.add_argument('args', nargs=argparse.REMAINDER, help='for test and ros2')
o = p.parse_args()
NAME = 'swc1_agent' if o.port == 8888 else 'swc1_agent_%d' % o.port

def linux(*cmd, root=False):
    if not WIN: return list(cmd)
    return ['wsl.exe'] + (['-d', o.distro] if o.distro else []) + (['-u', 'root'] if root else []) + ['-e', *cmd]

def out(*cmd):                              # (ok, stdout + stderr)
    r = subprocess.run(linux(*cmd), stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    return r.returncode == 0, r.stdout.replace(b'\0', b'').decode('utf-8', 'replace').strip()

def ros(cmd, tty=False):                    # command line for a shell command with ROS 2 in the container
    return linux('docker', 'exec', '-it' if tty else '-i', NAME, 'bash', '-c', ROS + cmd)

def running(): return out('docker', 'inspect', '-f', '{{.State.Running}}', NAME) == (True, 'true')

def start_docker():
    ok, text = out('docker', 'info')
    if ok: return
    if WIN:                                 # root in WSL needs no password
        print('starting docker in WSL', flush=True)
        subprocess.run(linux('service', 'docker', 'start', root=True), stdout=subprocess.DEVNULL)
        for _ in range(20):
            ok, text = out('docker', 'info')
            if ok: return
            time.sleep(1)
    sys.exit('docker does not work%s:\n%s' % ('' if WIN else ' (sudo service docker start ?)', text))

def start_agent():
    if running():
        print('using the agent that is already running (%s)' % NAME, flush=True); return False
    # not captured: the first time this shows the download of the image
    r = subprocess.run(linux('docker', 'run', '-d', '--rm', '--name', NAME, '--net=host', '-e', 'ROS_DOMAIN_ID=%d' % o.domain,
                             IMAGE, 'udp4', '--port', str(o.port), '-v4'), stdout=subprocess.DEVNULL)
    if r.returncode: sys.exit('the agent did not start')
    time.sleep(1)
    if not running(): sys.exit('the agent stopped at once: is UDP port %d in use in WSL / Linux?' % o.port)
    print('agent started, UDP port %d' % o.port, flush=True); return True

def start_relay(mine):
    if not WIN or out('wslinfo', '--networking-mode') == (True, 'mirrored'): return
    ok, text = out('hostname', '-I')
    if not ok or not text: sys.exit('no address of WSL: ' + text)
    try: lan = open_lan(o.port)
    except OSError as e:
        if not mine: return                 # the relay of the other window
        raise SystemExit('UDP port %d on Windows: %s (is udp_relay.py still running?)' % (o.port, e.strerror))
    threading.Thread(target=relay, args=(lan, text.split()[0], o.port), daemon=True).start()

connected = threading.Event()
def watch_agent():                          # the log also has the past: a board may be connected already
    q = subprocess.Popen(linux('docker', 'logs', '-f', NAME), stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    for line in q.stdout:
        if b'session established' in line and not connected.is_set():
            connected.set(); print('board connected to the agent', flush=True)

def hint():
    if not connected.wait(20):
        print('no board yet. Is it running, with AGENT_IP = the address of this PC? '
              'Is UDP %d allowed in the firewall?' % o.port, flush=True)

def put(name):                              # through stdin: no Windows / WSL path conversion
    with open(os.path.join(HERE, name), 'rb') as f:
        subprocess.run(linux('docker', 'exec', '-i', NAME, 'sh', '-c', 'cat > /tmp/' + name), stdin=f, check=True)

def wait_web(q):
    url = 'http://localhost:%d/' % o.web
    for _ in range(60):
        if q.poll() is not None: return
        try: urllib.request.urlopen(url, timeout=1).close()
        except OSError: time.sleep(0.5); continue
        if not o.no_browser: webbrowser.open(url)
        return
    print('no answer from %s' % url, flush=True)

def main():
    if o.mode == 'stop':
        ok, text = out('docker', 'stop', NAME); print('stopped' if ok else text); return 0 if ok else 1
    start_docker()
    if o.mode in ('shell', 'ros2') and running():
        return subprocess.run(ros(shlex.join(['ros2'] + o.args) if o.mode == 'ros2' else 'exec bash', sys.stdin.isatty())).returncode
    mine = start_agent()
    try:
        start_relay(mine)
        threading.Thread(target=watch_agent, daemon=True).start()
        if o.mode in ('graph', 'agent'): threading.Thread(target=hint, daemon=True).start()
        if o.mode == 'agent':
            print('Ctrl-C ends', flush=True)
            while running(): time.sleep(2)
            print('the agent has stopped'); return 1
        if o.mode == 'shell': return subprocess.run(ros('exec bash', True)).returncode
        if o.mode == 'ros2': return subprocess.run(ros(shlex.join(['ros2'] + o.args), sys.stdin.isatty())).returncode
        if o.mode == 'test':
            put('ros_test.py'); return subprocess.run(ros(shlex.join(['python3', '/tmp/ros_test.py'] + o.args))).returncode
        put('temp_graph.py'); put('temp_graph.html')
        q = subprocess.Popen(ros('exec python3 /tmp/temp_graph.py --port %d' % o.web), stdin=subprocess.DEVNULL)
        threading.Thread(target=wait_web, args=(q,), daemon=True).start()
        return q.wait()
    finally:
        # ending "docker exec" does not end the program in the container
        if mine: print('stopping the agent', flush=True); out('docker', 'stop', '-t', '2', NAME)
        elif o.mode == 'graph': out('docker', 'exec', NAME, 'pkill', '-f', 'temp_graph.py --port %d' % o.web)

try: rc = main()
except KeyboardInterrupt: rc = 0
sys.stdout.flush(); os._exit(rc)            # do not wait for the threads
