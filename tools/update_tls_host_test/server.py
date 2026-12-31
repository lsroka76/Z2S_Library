#!/usr/bin/env python3
"""Local HTTPS servers for test.cpp. Usage: server.py port chain key [port chain key ...]"""
import socket
import ssl
import sys
import threading


def serve(port, chain, key):
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.maximum_version = ssl.TLSVersion.TLSv1_2
    ctx.load_cert_chain(chain, key)
    s = socket.socket()
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind(("127.0.0.1", port))
    s.listen(8)
    while True:
        c, _ = s.accept()
        try:
            c.settimeout(5)
            t = ctx.wrap_socket(c, server_side=True)
            req = t.recv(4096)
            if b"/releases/latest" in req:
                t.sendall(b"HTTP/1.1 302 Found\r\nLocation: https://github.com/x/releases/tag/v9.8.7\r\n"
                          b"Content-Length: 0\r\n\r\n")
            else:
                t.sendall(b"HTTP/1.1 200 OK\r\nContent-Length: 100000\r\n\r\n" + b"z" * 100000)
            t.unwrap()
        except (OSError, ssl.SSLError):
            pass
        c.close()


a = sys.argv[1:]
for i in range(0, len(a), 3):
    threading.Thread(target=serve, args=(int(a[i]), a[i + 1], a[i + 2])).start()
