#!/usr/bin/env python3
# Test HTTP server for the z2s.http host sim. Usage: server.py <port> [certfile keyfile [ciphers]]
import json, ssl, sys, time, threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

BIG = ("x" * 1000 + "\n") * 100   # ~100 KB
OWM = json.dumps({"coord": {"lon": 19.94, "lat": 50.06},
                  "weather": [{"id": 800, "main": "Clear"}],
                  "main": {"temp": -2.5, "humidity": 86, "pressure": 1021},
                  "name": "Krak\u00f3w", "ok": True, "none": None})
FORECAST = json.dumps({"list": [{"dt": 1700000000 + k * 3600, "main": {"temp": k + 0.5}}
                                for k in range(60)], "city": {"name": "Krakow"}})

HOURLY = json.dumps({"hourly": {"time": ["2026-12-21T%02d:00" % (k % 24) for k in range(90)],
                                "t": [k - 0.5 for k in range(90)],
                                "code": [3, None, 71, True, {"a": 1}, [1]], "none": []}})

NEWS = json.dumps({"news": [
    {"title": "Zażółć", "url": "https://x/1", "skip": "a" * 50},
    {"title": "B" * 700, "url": None},
    {"url": "https://x/3"}] + [{"title": "t%d" % k, "url": k} for k in range(4, 80)]})

# about 660 KB, like the channel list of a big SUPLA account
CHANNELS = json.dumps([{"id": 1000 + k, "caption": "Kana\u0142 %d" % k, "filler": ["x" * 70] * 20,
                        "state": {"connected": k % 7 != 0, "value": k / 8}} for k in range(400)])

# A token server like SolarEdge's: every refresh token works once
TOKENS = {"n": 0, "refresh": "R0", "access": ""}
TLOCK = threading.Lock()

class H(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    def log_message(self, *a): pass

    def send(self, code, body, ctype="application/json", extra=None):
        b = body.encode() if isinstance(body, str) else body
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(b)))
        for k, v in (extra or {}).items(): self.send_header(k, v)
        self.end_headers()
        if self.command != "HEAD": self.wfile.write(b)

    def chunked(self, body, sizes=(1, 7, 100, 4096)):
        b = body.encode()
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.send_header("Transfer-Encoding", "chunked")
        self.end_headers()
        i, k = 0, 0
        while i < len(b):
            n = sizes[k % len(sizes)]; k += 1
            part = b[i:i + n]; i += n
            self.wfile.write(b"%x;ext=1\r\n" % len(part) + part + b"\r\n")
            self.wfile.flush()
        self.wfile.write(b"0\r\nX-Trailer: yes\r\n\r\n")

    def route(self):
        p = self.path.split("?")[0]
        q = self.path.split("?")[1] if "?" in self.path else ""
        n = int(self.headers.get("Content-Length") or 0)
        body = self.rfile.read(n) if n else b""
        if p == "/json": return self.send(200, OWM)
        if p == "/forecast": return self.send(200, FORECAST)
        if p == "/hourly": return self.send(200, HOURLY)
        if p == "/news": return self.send(200, NEWS)
        if p == "/chunked": return self.chunked(OWM)
        if p == "/chunked-big": return self.chunked(BIG, (4096, 3000, 17))
        if p == "/close":
            self.wfile.write(b"HTTP/1.0 200 OK\r\nContent-Type: text/plain\r\n\r\nclose-delimited body")
            self.close_connection = True; return
        if p == "/notify":
            # like api.open-meteo.com: chunked response, then close_notify and
            # FIN (or RST with ?rst) right behind it, in one burst
            b = OWM.encode()
            msg = (b"HTTP/1.1 200 OK\r\nContent-Type: application/json; charset=utf-8\r\n"
                   b"Transfer-Encoding: chunked\r\nConnection: close\r\n\r\n" +
                   b"%x\r\n" % len(b) + b + b"\r\n0\r\n\r\n")
            c = self.connection
            if q == "rst":
                import socket, struct
                c.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack("ii", 1, 0))
            c.sendall(msg)
            if hasattr(c, "unwrap"):
                c.settimeout(0.3)
                try: c.unwrap()
                except Exception: pass
            self.close_connection = True; return
        if p == "/big": return self.send(200, BIG, "text/plain")
        if p == "/nulls": return self.send(200, '[{"on":true,"a":1},{"on":false,"a":null},{"on":null,"a":"x"},{"a":{"b":1}},{"on":true,"a":[1]}]')
        if p == "/channels": return self.send(200, CHANNELS)
        if p == "/html": return self.send(200, "<html><body>hi</body></html>", "text/html")
        if p == "/redirect": return self.send(302, "", extra={"Location": "/json"})
        if p == "/redirect-abs":
            host = self.headers.get("Host")
            return self.send(301, "", extra={"Location": "http://%s/json" % host})
        if p == "/redirect-to": return self.send(302, "", extra={"Location": q})
        if p == "/see-other": return self.send(303, "", extra={"Location": "/echo"})
        if p == "/loop": return self.send(302, "", extra={"Location": "/loop"})
        if p == "/slow": time.sleep(float(q or 3)); return self.send(200, '{"slow":true}')
        if p == "/trickle":
            self.send_response(200); self.send_header("Content-Length", "20"); self.end_headers()
            for c in b"abcdefghijklmnopqrst":
                self.wfile.write(bytes([c])); self.wfile.flush(); time.sleep(0.05)
            return
        if p == "/hang": time.sleep(60); return
        if p == "/status": return self.send(int(q), '{"status":%s}' % q)
        if p == "/echo":
            return self.send(200, json.dumps({
                "method": self.command, "body": body.decode(errors="replace"),
                "ctype": self.headers.get("Content-Type"),
                "auth": self.headers.get("Authorization"),
                "xnum": self.headers.get("X-Num"),
                "host": self.headers.get("Host"), "ua": self.headers.get("User-Agent"),
                "path": self.path}))
        if p == "/token":
            how = q.split("&")[0]
            if how == "reset":
                TOKENS.update(n=0, refresh="R0", access="")
                return self.send(200, "{}")
            if how == "sync":      # as if this process had given out what "pad" did
                TOKENS.update(n=3, refresh="R90")
                return self.send(200, "{}")
            if how == "pad":       # on the server behind tlsproxy: another process
                return self.send(200, json.dumps({"access_token": "A90", "refresh_token": "R90",
                                                  "expires_in": 7200, "pad": "p" * 9000}))
            if "form" in (self.headers.get("Content-Type") or ""):
                from urllib.parse import parse_qs
                d = {k: v[0] for k, v in parse_qs(body.decode()).items()}
            else:
                try: d = json.loads(body)
                except ValueError: return self.send(400, '{"error":"invalid_request"}')
            if d.get("client_secret") != 's"e\\c&r=t':
                return self.send(401, json.dumps({"error": "invalid_client"}))
            with TLOCK:
                if d.get("refresh_token") != TOKENS["refresh"]:
                    return self.send(400, json.dumps({"error": "invalid_grant", "sent": d.get("refresh_token")}))
                a = {"access_token": TOKENS["access"], "refresh_token": TOKENS["refresh"], "expires_in": 7200}
                if how in ("", "nested", "long"):
                    TOKENS["n"] += 1
                    TOKENS["access"] = a["access_token"] = "A%d" % TOKENS["n"]
                    TOKENS["refresh"] = a["refresh_token"] = "R%d" % TOKENS["n"] + ("z" * 500 if how == "long" else "")
            if how == "nested": a = {"data": {"tokens": [a["access_token"], a["refresh_token"]]}, "copy": a["refresh_token"], "expires_in": 7200}
            if how == "part": del a["refresh_token"]; a["access_token"] = "NEW"
            if how == "number": a["refresh_token"] = 12345; a["access_token"] = "NEW"
            if how == "bad": a["refresh_token"] = "a\nb"; a["access_token"] = "NEW"
            if how == "nul": a["refresh_token"] = "a\0b"; a["access_token"] = "NEW"
            if how == "toolong": a["refresh_token"] = "y" * 513; a["access_token"] = "NEW"
            if how == "empty": a["refresh_token"] = ""; a["access_token"] = "NEW"
            if how == "err": a["access_token"] = "NEW"; return self.send(500, json.dumps(a))
            if how == "html": return self.send(200, "<html>NEW</html>", "text/html")
            if how == "cut":
                b = json.dumps(a).encode()
                self.wfile.write(b"HTTP/1.1 200 OK\r\nContent-Length: %d\r\n\r\n" % (len(b) + 50) + b)
                self.close_connection = True; return
            if how == "redir": return self.send(303, "", extra={"Location": "/json"})
            return self.send(200, json.dumps(a))
        if p == "/whoami":
            ok = self.headers.get("Authorization") == "Bearer " + TOKENS["access"]
            return self.send(200 if ok else 401, "{}")
        if p == "/empty": return self.send(200, "", "text/plain")
        if p == "/badcl":
            self.wfile.write(b"HTTP/1.1 200 OK\r\nContent-Length: 100\r\n\r\nshort")
            self.close_connection = True; return
        if p == "/garbage":
            self.wfile.write(b"\x16\x03\x01garbage\r\n\r\n"); self.close_connection = True; return
        return self.send(404, '{"err":"not found"}')

    do_GET = do_POST = do_PUT = do_PATCH = do_DELETE = do_HEAD = route

def main():
    port = int(sys.argv[1])
    srv = ThreadingHTTPServer(("127.0.0.1", port), H)
    srv.daemon_threads = True
    if len(sys.argv) > 3:
        ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        ctx.load_cert_chain(sys.argv[2], sys.argv[3])
        # like servers with several sites: no/unknown SNI -> no handshake
        def sni(sslobj, name, c):
            if name != "localhost":
                return ssl.ALERT_DESCRIPTION_UNRECOGNIZED_NAME
        ctx.sni_callback = sni
        if len(sys.argv) > 4:   # e.g. ECDHE+CHACHA20 (TLS 1.2 suites)
            ctx.maximum_version = ssl.TLSVersion.TLSv1_2
            ctx.set_ciphers(sys.argv[4])
        srv.socket = ctx.wrap_socket(srv.socket, server_side=True)
    srv.serve_forever()

main()
