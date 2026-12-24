#!/usr/bin/env python3
"""Página web en el PC, sin la placa: python3 tools/web/dev.py [--port 8080] [--code 1234] [--quiet]

Sirve web/index.html (se relee en cada carga) con una partida de demostración que avanza sola. Con --quiet no avanza, y se maneja
con http://127.0.0.1:8080/dev?m+e2e4 (órdenes de tools/web/feed.cpp, separadas por comas). /dev?drop corta a todos los espectadores.
Para jugar en red: /dev?open+w+5+Ana ofrece la partida, /dev?yes acepta a quien pida sitio y /dev?hm+e2e4 juega por el anfitrión. Con
--nolive no se puede mirar, solo jugar. Necesita ArduinoJson: haber compilado antes el proyecto (pio run -e jc1060p470).
"""
import argparse, http.server, os, pathlib, queue, subprocess, sys, threading, time, urllib.parse

ROOT = pathlib.Path(__file__).resolve().parents[2]
ap = argparse.ArgumentParser()
ap.add_argument("--port", type=int, default=8080)
ap.add_argument("--code", default="")
ap.add_argument("--host", default="127.0.0.1", help="0.0.0.0 para que entren otros aparatos de la red")
ap.add_argument("--quiet", action="store_true")
ap.add_argument("--nolive", action="store_true")
args = ap.parse_args()

exe = ROOT / f".pio/webfeed-{args.port}"
exe.parent.mkdir(exist_ok=True)
inc = [f"-I{ROOT / d}" for d in ("src/engine", "src/game", "src/config", "src/web", "src/netplay", "include", "test/native_shim", ".pio/libdeps/jc1060p470/ArduinoJson/src")]
src = [str(p) for d in ("engine", "game", "config", "web", "netplay") for p in (ROOT / "src" / d).glob("*.cpp")]
subprocess.run(["c++", "-std=gnu++17", "-O1", "-w", *inc, str(ROOT / "tools/web/feed.cpp"), *src, "-o", str(exe)], check=True)
feed = subprocess.Popen([str(exe)], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, bufsize=1)

lock = threading.Lock()
state, moves, player, viewers, players, fails = "", "", "", {}, {}, 0
HELLO = f"hello {int(not args.nolive)} {int(bool(args.code))}"


def order(cmd):
    global state, moves, player
    with lock:
        before = state, player
        feed.stdin.write(cmd.replace("\n", " ") + "\n")
        feed.stdin.flush()
        state, moves, player, reply = (feed.stdout.readline().strip() for _ in range(4))
        if cmd.startswith(("seat", "hello")) or (state, player) == before and cmd.startswith("cmd"):
            return reply
        for q in viewers.values():
            q.put(f"data:{state}")
        for q in players.values():
            q.put("?")
        return reply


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
        if url.path == "/api/hello":
            return self.reply(order(HELLO), "application/json")
        key = arg.get("p", [""])[0]
        seat = int(order("seat " + key)) if key.isalnum() else 0
        if url.path == "/api/events" and key:
            return self.seated(key, arg.get("c", [""])[0])
        if url.path.startswith("/api/") and args.nolive and not seat:
            return self.reply("", "text/plain", 403)
        if url.path.startswith("/api/") and not seat and args.code and arg.get("k", [""])[0] != args.code:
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
        self.stream()
        try:
            self.wfile.write(f"data:{state}\n\n".encode())
            while True:
                try:
                    s = q.get(timeout=10)
                except queue.Empty:
                    s = "event:p\ndata:"
                if s is None:
                    return
                self.wfile.write((s + "\n\n").encode())
        except OSError:
            pass
        finally:
            with lock:
                if viewers.get(me) is q:
                    del viewers[me]


    def stream(self):
        self.close_connection = True
        self.send_response(200)
        self.send_header("Content-Type", "text/event-stream")
        self.send_header("Connection", "close")
        self.end_headers()

    def seated(self, key, tab):   # quien juega o ha pedido sitio, como WebServer::push() en el aparato
        q, was = queue.Queue(), order("seat " + key)
        self.stream()
        with lock:
            if key in players:
                players[key].put("event:other\ndata:" if players[key].tab != tab else None)
            q.tab = tab
            players[key] = q
        try:
            if was == "1":
                self.wfile.write(b"event:ask\ndata:\n\n")
            order(f"link {key} 1")
            while True:
                try:
                    s = q.get(timeout=10)
                except queue.Empty:
                    s = "event:p\ndata:"
                if s == "?":
                    now = order("seat " + key)
                    s = ("event:no\ndata:" if was == "1" else "event:end\ndata:") if now == "0" else f"data:{player}" if now == "2" else ""
                    was = now
                if s is None:
                    return
                if s:
                    self.wfile.write((s + "\n\n").encode())
                if s.startswith(("event:no", "event:end", "event:other")):
                    return
        except OSError:
            pass
        finally:
            with lock:
                mine = players.get(key) is q
                if mine:
                    del players[key]
            if mine:
                order(f"link {key} 0")

    def do_POST(self):
        url = urllib.parse.urlsplit(self.path)
        body = self.rfile.read(int(self.headers.get("Content-Length", 0))).decode()
        if self.headers.get("X-Ajedrez") is None:
            return self.reply("", "text/plain", 403)
        out = order("join 1 " + body if url.path == "/api/join" else "cmd " + body)
        self.reply(out, "application/json", 200 if out else 400)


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
srv = http.server.ThreadingHTTPServer((args.host, args.port), Handler)
srv.daemon_threads = True
try:
    srv.serve_forever()
except KeyboardInterrupt:
    pass
