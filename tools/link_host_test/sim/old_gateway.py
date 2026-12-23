#!/usr/bin/env python3
"""Port 1234 of an older gateway (127.0.0.33) and of one that accepts the
connection but never answers (127.0.0.34). Checks the commands it got."""
import socket, sys, threading, time
got = []
def serve(ip, answer):
    s = socket.socket(); s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind((ip, 1234)); s.listen(5); keep = []
    while True:
        c, _ = s.accept()
        if not answer: keep.append(c); continue
        got.append(c.makefile().readline()); c.sendall(b"OK\n"); c.close()
for a in (("127.0.0.33", True), ("127.0.0.34", False)):
    threading.Thread(target=serve, args=a, daemon=True).start()
time.sleep(float(sys.argv[1]))
want = ["Z2SCMD0100300000000\n", "Z2SCMD16021004-0000512\n", "Z2SCMD1702100400004000\n"]
ok = sorted(got) == sorted(want)
print("old gateway:", "ok" if ok else f"FAILED {got}")
sys.exit(not ok)
