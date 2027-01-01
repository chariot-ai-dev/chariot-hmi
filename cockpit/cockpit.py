"""cockpit: who drives, what they ask, what happened; and the page that shows it. Python's standard library only.

It knows nothing of a simulator. Whoever moves the chair makes a Cockpit, serves it, and calls it (README.md):
  wish()               what the rider asks now, already judged: silence, an old picture or no driver is no wish
  wishes()             the same with every message since the last call before it
  requests()           what was asked in words since the last call: a voice assistant's words, or the page's
  horn, light          how often the driver pressed the horn; and the light switch: auto, off, on
  wanted()             the views somebody looks at; only these need a picture
  picture(view, ...)   the newest picture of a view, as JPEG
  status(...)          what the chair does now
  event(...)           one line of the log

Watching is open to all who reach the address. Driving needs the code of this run. One browser drives at a time."""
import hmac
import json
import math
import os
import re
import secrets
import socket
import threading
import time
from collections import deque, namedtuple
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from ipaddress import ip_address
from pathlib import Path
from urllib.parse import parse_qs, urlsplit

VIEWS = ("rl", "fl", "egg", "fr", "rr")
LIGHTS = ("auto", "off", "on")
SILENCE = 0.3                          # s without a message from the driver: the stick counts as let go
OLD = 1.0                              # s: a picture older than this is no picture to drive by
LEASE, AWAY = 5.0, 60.0                # s without a message, or with the page not in front: the seat is free again
LOOKED = 2.0                           # s a view stays wanted after somebody asked for it
WRONG = 5                              # wrong codes in a minute, from all together; then a minute's rest

Wish = namedtuple("Wish", "forward right button why")      # -1..1, + forward, + right; WHY: None, or why there is no wish
NONE = Wish(0.0, 0.0, False, None)


class Cockpit:
    def __init__(self, code, log=None, clock=time.monotonic):
        self.told = -math.inf
        self.run = secrets.token_hex(4)                      # a page of an earlier run loads itself again
        self.code, self.clock, self.path = code, clock, log
        self.lock = threading.Condition()
        self.token, self.last, self.here, self.stick, self.number = None, -math.inf, -math.inf, NONE, -1
        self.seen = -math.inf                                # when the picture was taken that the driver looks at
        self.pictures, self.asked, self.taken = {}, {}, {}
        self.hands = deque(maxlen=100)                       # every message since the chair last asked: (when, Wish)
        self.now, self.events, self.count, self.turn = {}, deque(maxlen=400), 0, 0
        self.wrong, self.place, self.words = deque(maxlen=WRONG), False, deque(maxlen=8)
        self.horn, self.light = 0, "auto"
        self.file = open(log, "a", buffering=1) if log else None

    # ---- the rider's side
    def take(self, code):
        """→ (token, None) or (None, why not)"""
        with self.lock:
            t = self.clock()
            if len(self.wrong) == WRONG and t - self.wrong[0] < 60.0:
                return None, "too many wrong codes, wait a minute"
            if not isinstance(code, str) or not hmac.compare_digest(code.strip().upper().encode(), self.code.encode()):
                self.wrong.append(t)
                return None, "wrong code"
            if self.token and t - self.last < LEASE and t - self.here < AWAY:
                return None, "someone else drives"
            self.token, self.last, self.here, self.stick, self.number, self.seen = secrets.token_urlsafe(16), t, t, NONE, -1, -math.inf
            token = self.token
        self.event("cockpit", did="a driver takes the stick")
        return token, None

    def leave(self, token):
        with self.lock:
            if not self._is(token):
                return False
            self.token, self.stick = None, NONE
        self.event("cockpit", did="the driver leaves", why="left the seat")
        return True

    def push(self, token, m):
        """One message of the driver's stick {n, forward, right, button, seen, away}: → None or why it is refused.
        AWAY: the page is not in front, its hand may be anywhere."""
        try:
            n, f, r = int(m["n"]), float(m["forward"]), float(m["right"])
            seen, button, away = int(m.get("seen", -1)), m["button"], m.get("away", False)
        except (KeyError, TypeError, ValueError, OverflowError):
            return "not a stick message"
        if not (math.isfinite(f) and math.isfinite(r) and isinstance(button, bool) and isinstance(away, bool)):
            return "not a stick message"
        with self.lock:
            if not self._is(token):
                return "not the driver"
            if n <= self.number:
                return "late"                                # overtaken on the way: an older wish never replaces a newer one
            self.number, self.last = n, self.clock()
            self.here = self.here if away else self.last
            self.seen = self.taken.get(seen, self.seen)
            size = max(1.0, math.hypot(f, r))
            self.stick = Wish(0.0, 0.0, False, "the page is not in front") if away else Wish(f / size, r / size, button, None)
            self.hands.append((self.last, self.stick))
        return None

    def move(self, token):
        with self.lock:
            self.place = self.place or self._is(token)
            return self._is(token)

    def ask(self, token, m):
        """A wish in words, from the driver's page or a voice assistant that has the driver's token: {"intent": …, its values, "u", "v", "seen"}. What it means is
        the chair's to judge."""
        with self.lock:
            if self._is(token):
                self.words.append(m)
            return self._is(token)

    def sound(self, token):
        """The driver presses the horn. How often it may sound is the chair's to judge."""
        with self.lock:
            self.horn += self._is(token)
            return self._is(token)

    def lamp(self, token, light):
        """The driver turns the light switch. → None or why it is refused"""
        with self.lock:
            if not self._is(token):
                return "not the driver"
            if light not in LIGHTS:
                return "not a light"
            self.light = light
        self.event("rider", asked="light " + light)
        return None

    def requests(self):
        with self.lock:
            out = list(self.words)
            self.words.clear()
            return out

    def _is(self, token):
        return bool(self.token) and isinstance(token, str) and hmac.compare_digest(token.encode(), self.token.encode())

    # ---- the chair's side
    def wishes(self):
        """[(when, Wish)], the last one now: what the hand did since the last call, so that no short press and no moment of letting go is lost
        between two steps of the chair."""
        now = self.wish()
        with self.lock:
            t, since = self.clock(), list(self.hands)
            self.hands.clear()
        return ([] if now.why else since) + [(t, now)]

    def wish(self):
        gone = False
        with self.lock:
            t = self.clock()
            if self.token and (t - self.last > LEASE or t - self.here > AWAY):
                self.token, self.stick, gone = None, NONE, True
            if not self.token:
                out = Wish(0.0, 0.0, False, "nobody drives")
            elif t - self.last > SILENCE:
                out = Wish(0.0, 0.0, False, "no word from the joystick")
            elif self.stick.why:
                out = self.stick
            elif t - self.seen > OLD:
                out = Wish(0.0, 0.0, False, "the picture is old")
            else:
                out = self.stick
        if gone:
            self.event("cockpit", did="the seat is free", why="no word from the driver")
        return out

    def new_place(self):
        """True once after the driver asked for another place."""
        with self.lock:
            out, self.place = self.place, False
            return out

    def wanted(self):
        with self.lock:
            t = self.clock()
            return {v for v, at in self.asked.items() if t - at < LOOKED}

    def picture(self, view, number, taken, jpeg):
        """NUMBER grows with every moment of the world; TAKEN: this clock's time at which it was so."""
        with self.lock:
            self.pictures[view] = number, taken, jpeg
            self.taken[number] = taken
            while len(self.taken) > 200:
                del self.taken[next(iter(self.taken))]
            self.lock.notify_all()

    def status(self, **what):
        with self.lock:
            self.now, self.told = what, self.clock()

    def event(self, who, asked="", did="", why="", show=True, **more):
        """SHOW False: only into the file."""
        with self.lock:
            line = dict(time=time.strftime("%H:%M:%S", time.localtime()) + ".%03d" % (time.time() % 1 * 1000), who=who, asked=asked, did=did, why=why)
            if show:
                self.count += 1
                self.events.append(dict(line, n=self.count))
            if self.file:
                self.file.write(json.dumps(dict(line, unix=round(time.time(), 3), **more)) + "\n")

    # ---- the page's side
    def view(self, since, token=None):
        with self.lock:
            t = self.clock()
            return dict(self.now, run=self.run, light=self.light, news_ms=round(min(1e9, 1000 * (t - self.told))), driver="you" if self._is(token) else "other" if self.token and t - self.last < LEASE else "none",
                        events=[e for e in self.events if e["n"] > since], log=bool(self.file))

    def newest(self, view, after, wait):
        """The picture of VIEW after number AFTER, waited for at most WAIT s: (number, age in s, jpeg) or None."""
        end = self.clock() + wait
        with self.lock:
            while True:
                t = self.clock()
                self.asked[view] = t
                p = self.pictures.get(view)
                if p and p[0] > after and (t - p[1] < OLD or t >= end):       # an old one only when no other comes
                    return p[0], t - p[1], p[2]
                if t >= end:
                    return None
                self.lock.wait(min(0.5, end - t))


PAGE = Path(__file__).resolve().parent / "page"
FILES = {"/": ("index.html", "text/html"), "/style.css": ("style.css", "text/css"), "/app.js": ("app.js", "text/javascript"),
         "/stick.js": ("stick.js", "text/javascript"), "/signals.js": ("signals.js", "text/javascript")}


def known_host(header):
    """localhost or a bare address. A name could belong to another web page that wants to read this one (DNS rebinding)."""
    name = re.sub(r":\d+$", "", header or "").strip("[]")
    try:
        return name == "localhost" or bool(ip_address(name))
    except ValueError:
        return False


def handler(cockpit):
    class Handler(BaseHTTPRequestHandler):
        server_version, sys_version, timeout, protocol_version = "chariot-cockpit", "", 30, "HTTP/1.1"
        wbufsize = 65536                                     # head and body leave together

        def do_GET(self):
            if not known_host(self.headers.get("Host")):
                return self.send_error(403)
            url = urlsplit(self.path)
            q = {k: v[0] for k, v in parse_qs(url.query).items()}
            try:
                after = int(q.get("after", -1))
            except ValueError:
                return self.send_error(400)
            if url.path in FILES:
                name, kind = FILES[url.path]
                return self.reply((PAGE / name).read_bytes(), kind + "; charset=utf-8")
            if url.path == "/state":
                return self.reply(json.dumps(cockpit.view(after, self.headers.get("X-Driver"))).encode())
            if url.path == "/log" and cockpit.path:
                return self.reply(Path(cockpit.path).read_bytes(), "application/jsonl",
                                  {"Content-Disposition": 'attachment; filename="%s"' % os.path.basename(cockpit.path)})
            if url.path.startswith("/picture/") and url.path[9:] in VIEWS:
                p = cockpit.newest(url.path[9:], after, 2.0)
                if not p:
                    return self.reply(b"", code=204)
                return self.reply(p[2], "image/jpeg", {"X-Number": str(p[0]), "X-Age-Ms": "%.0f" % (1000 * p[1])})
            return self.send_error(404)

        def do_POST(self):
            """Only from this page itself: another web page cannot send this type, or this Origin, here."""
            origin = self.headers.get("Origin")
            size = self.headers.get("Content-Length", "")
            self.close_connection = True                     # until the body is read
            if not known_host(self.headers.get("Host")) or origin and urlsplit(origin).netloc != self.headers.get("Host") \
                    or self.headers.get("Content-Type") != "application/json" or not size.isdigit() or int(size) > 1000:
                return self.send_error(403)
            try:
                m = json.loads(self.rfile.read(int(size)))
                assert isinstance(m, dict)
            except (ValueError, AssertionError):
                return self.send_error(400)
            self.close_connection = False
            token, why = self.headers.get("X-Driver"), None
            if self.path == "/drive":
                token, why = cockpit.take(m.get("code"))
                return self.reply(json.dumps(dict(token=token, why=why)).encode(), code=200 if token else 403)
            if self.path == "/stick":
                why = cockpit.push(token, m)
            elif self.path == "/leave":
                why = None if cockpit.leave(token or m.get("token")) else "not the driver"
            elif self.path == "/ask":
                why = None if cockpit.ask(token, m) else "not the driver"
            elif self.path == "/horn":
                why = None if cockpit.sound(token) else "not the driver"
            elif self.path == "/light":
                why = cockpit.lamp(token, m.get("light"))
            elif self.path == "/place":
                why = None if cockpit.move(token) else "not the driver"
            else:
                return self.send_error(404)
            return self.reply(json.dumps(dict(why=why)).encode(), code=403 if why == "not the driver" else 200)

        def reply(self, body, kind="application/json", more=None, code=200):
            head = {"Content-Type": kind, "Content-Length": str(len(body)), "Cache-Control": "no-store", "X-Content-Type-Options": "nosniff",
                    "Referrer-Policy": "no-referrer",
                    "Content-Security-Policy": "default-src 'none'; script-src 'self'; style-src 'self'; connect-src 'self'; img-src blob:; "
                                               "base-uri 'none'; form-action 'none'; frame-ancestors 'none'", **(more or {})}
            self.send_response(code)
            for k, v in head.items():
                self.send_header(k, v)
            self.end_headers()
            self.wfile.write(body)

        def address_string(self):
            return "page"

        def log_message(self, *_):
            pass
    return Handler


class UnixServer(ThreadingHTTPServer):
    address_family, daemon_threads, request_queue_size = socket.AF_UNIX, True, 32

    def server_bind(self):
        if os.path.lexists(self.server_address):
            os.unlink(self.server_address)
        old = os.umask(0o177)                                # only this user may open it
        try:
            self.socket.bind(self.server_address)
        finally:
            os.umask(old)
        self.server_name, self.server_port = "cockpit", 0

    def handle_error(self, *_):                              # a browser that went away
        pass


class LocalServer(ThreadingHTTPServer):
    daemon_threads = True

    def handle_error(self, *_):
        pass


def serve(cockpit, where):
    """WHERE: the path of a Unix socket, or a port on 127.0.0.1. Nothing else can be asked for."""
    server = LocalServer(("127.0.0.1", where), handler(cockpit)) if isinstance(where, int) else UnixServer(str(where), handler(cockpit))
    threading.Thread(target=server.serve_forever, daemon=True).start()
    return server


def new_code():
    """Easy to read out: no 0, O, 1, I."""
    return "".join(secrets.choice("ABCDEFGHJKLMNPQRSTUVWXYZ23456789") for _ in range(8))
