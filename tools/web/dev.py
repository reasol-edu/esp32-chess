#!/usr/bin/env python3
"""Página web en el PC, sin la placa: python3 tools/web/dev.py [--port 8080] [--code 1234] [--quiet]

Sirve web/index.html (se relee en cada carga) con una partida de demostración que avanza sola. Con --quiet no avanza, y se maneja
con http://127.0.0.1:8080/dev?m+e2e4 (órdenes de tools/web/feed.cpp, separadas por comas). /dev?drop corta a todos los espectadores.
"""
import argparse, http.server, os, pathlib, queue, subprocess, sys, threading, time, urllib.parse

ROOT = pathlib.Path(__file__).resolve().parents[2]
ap = argparse.ArgumentParser()
ap.add_argument("--port", type=int, default=8080)
ap.add_argument("--code", default="")
ap.add_argument("--quiet", action="store_true")
args = ap.parse_args()

exe = ROOT / f".pio/webfeed-{args.port}"
exe.parent.mkdir(exist_ok=True)
inc = [f"-I{ROOT / d}" for d in ("src/engine", "src/game", "src/config", "src/web", "test/native_shim")]
src = [str(p) for d in ("engine", "game", "config", "web") for p in (ROOT / "src" / d).glob("*.cpp")]
subprocess.run(["c++", "-std=gnu++17", "-O1", "-w", *inc, str(ROOT / "tools/web/feed.cpp"), *src, "-o", str(exe)], check=True)
feed = subprocess.Popen([str(exe)], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, bufsize=1)

lock = threading.Lock()
state, moves, viewers, fails = "", "", {}, 0


def order(cmd):
    global state, moves
    with lock:
        feed.stdin.write(cmd + "\n")
        feed.stdin.flush()
        state, moves = feed.stdout.readline().strip(), feed.stdout.readline().strip()
        for q in viewers.values():
            q.put(state)


class Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *a):
        pass

    def reply(self, body, kind, code=200, extra=()):
        body = body if isinstance(body, bytes) else body.encode()
        self.send_response(code)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(body)))
        for k, v in extra:
            self.send_header(k, v)
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        global fails
        url = urllib.parse.urlsplit(self.path)
        arg = urllib.parse.parse_qs(url.query)
        if url.path == "/":
            html = subprocess.run([sys.executable, str(ROOT / "scripts/embed_web.py"), "/dev/stdout"], capture_output=True, check=True).stdout
            return self.reply(html, "text/html; charset=utf-8")
        if url.path == "/dev":
            for c in urllib.parse.unquote_plus(url.query).split(","):
                if c == "drop":
                    for q in list(viewers.values()):
                        q.put(None)
                else:
                    order(c)
            return self.reply(state, "application/json")
        if url.path.startswith("/api/") and args.code and arg.get("k", [""])[0] != args.code:
            fails += "k" in arg
            return self.reply("", "text/plain", 429 if fails >= 5 else 401, [("Retry-After", "60")])
        if url.path == "/api/moves":
            return self.reply(moves, "application/json")
        if url.path != "/api/events":
            return self.reply("", "text/plain", 404)
        me = arg.get("c", [str(time.time())])[0]
        q = queue.Queue()
        with lock:
            if me in viewers:
                viewers[me].put(None)
            viewers[me] = q
        self.close_connection = True
        self.send_response(200)
        self.send_header("Content-Type", "text/event-stream")
        self.send_header("Connection", "close")
        self.end_headers()
        try:
            self.wfile.write(f"data:{state}\n\n".encode())
            while True:
                try:
                    s = q.get(timeout=10)
                except queue.Empty:
                    s = ""
                if s is None:
                    return
                self.wfile.write((f"data:{s}\n\n" if s else "event:p\ndata:\n\n").encode())
        except OSError:
            pass
        finally:
            with lock:
                if viewers.get(me) is q:
                    del viewers[me]


def demo():
    while True:
        order("new 2 5 Ana Luis")
        left, side, t = [300000, 300000], 0, 0
        while '"over":0' in state:
            time.sleep(2.5)
            order("auto")
            t += 1
            left[side] -= 2500 if t > 1 else 0
            side ^= 1
            running = int('"over":0' in state)
            order(f"clock {left[0]} {left[1]} {running}")
        time.sleep(8)


order("new 1 3 Ana" if args.quiet else "new 2 5 Ana Luis")
if not args.quiet:
    threading.Thread(target=demo, daemon=True).start()
print(f"http://127.0.0.1:{args.port}", flush=True)
srv = http.server.ThreadingHTTPServer(("127.0.0.1", args.port), Handler)
srv.daemon_threads = True
try:
    srv.serve_forever()
except KeyboardInterrupt:
    pass
