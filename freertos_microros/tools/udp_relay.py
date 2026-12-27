#!/usr/bin/env python3
"""Forwards UDP from the LAN to a micro-ROS agent inside WSL2 (NAT mode), and back. Run it with
the Windows Python: python udp_relay.py <address of WSL, see "hostname -I"> [port]"""
import socket, sys, threading
wsl = sys.argv[1]; port = int(sys.argv[2]) if len(sys.argv) > 2 else 8888
lan = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); lan.bind(('0.0.0.0', port))
if hasattr(socket, 'SIO_UDP_CONNRESET'): lan.ioctl(socket.SIO_UDP_CONNRESET, False)
peers = {}
def back(s, a):
    while True:
        try: lan.sendto(s.recv(65535), a)
        except ConnectionError: pass          # agent not running (yet)
print('relay: UDP %d -> %s:%d' % (port, wsl, port), flush=True)
while True:
    try: d, a = lan.recvfrom(65535)
    except ConnectionError: continue
    if a not in peers:
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); s.connect((wsl, port)); peers[a] = s
        threading.Thread(target=back, args=(s, a), daemon=True).start(); print('client %s:%d' % a, flush=True)
    try: peers[a].send(d)
    except ConnectionError: pass
