#!/usr/bin/env python3
"""display.py: the display of the simulated chair. Python's standard library only.

  <feed> | web/display.py                      read the feed from standard input
  web/display.py --socket <path>               or from a Unix socket, for more than one feeder at once
  web/display.py --check < feed.jsonl          only check a feed, line by line

Then open http://127.0.0.1:8460/ . FEED.md describes the feed.

It only shows: nothing on the page or in this server can move or stop the chair. There is NO login. It therefore listens on this
machine only; --bind <address> lets everyone on that network see what the page shows."""
import argparse
import json
import math
import os
import re
import socket
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from ipaddress import ip_address
from pathlib import Path

SCHEMA = 1
OLD_AFTER_MS = 1000          # a part older than this is not drawn and not called current
MAX_LINE = 1_000_000         # bytes
MAX_CELLS = 400              # rows, and cells in a row
SOURCES = ("simulation", "example")
MODES = ("manual", "self_driving", "stopped", "handed_over")
LEVELS = ("NORMAL", "DEFENSIVE", "STOP")
KINDS = ("person", "vehicle", "mobility", "other")
MADE_BY = ("simulator", "depth", "visual_model")
REASON = re.compile(r"[a-z0-9_]{1,40}(:[a-z0-9_]{1,40})?")


class Refused(ValueError):
    pass


def _object(v, keys, where, optional=()):
    if not isinstance(v, dict):
        raise Refused("%s is not an object" % where)
    missing, extra = set(keys) - set(v), set(v) - set(keys) - set(optional)
    if missing or extra:
        raise Refused("%s: %s" % (where, "missing " + ", ".join(sorted(missing)) if missing else "unknown " + ", ".join(sorted(map(repr, extra)))[:80]))
    return v


def _number(v, where, low, high):
    if isinstance(v, bool) or not isinstance(v, (int, float)) or not math.isfinite(v) or not low <= v <= high:
        raise Refused("%s must be a number from %g to %g" % (where, low, high))
    return v


def _one_of(v, allowed, where):
    if not isinstance(v, str) or v not in allowed:
        raise Refused("%s must be one of %s" % (where, ", ".join(allowed)))


def _reason(v, where):
    if v is not None and not (isinstance(v, str) and REASON.fullmatch(v)):
        raise Refused("%s must be null or a word such as crossing or camera_lost:front_left" % where)


def _list(v, where, most):
    if not isinstance(v, list) or len(v) > most:
        raise Refused("%s must be a list of at most %d" % (where, most))
    return v


def _mode(d):
    _object(d, ("name", "reason"), "mode")
    _one_of(d["name"], MODES, "mode.name")
    _reason(d["reason"], "mode.reason")


def _drive(d):
    _object(d, ("level", "reason"), "drive")
    _one_of(d["level"], LEVELS, "drive.level")
    _reason(d["reason"], "drive.reason")


def _chair(d):
    _object(d, ("speed_mps", "front_m", "rear_m", "half_width_m"), "chair")
    _number(d["speed_mps"], "chair.speed_mps", -20, 20)
    for k in ("front_m", "rear_m", "half_width_m"):
        _number(d[k], "chair." + k, 0.01, 5)


def _map(d):
    _object(d, ("cell_m", "front_m", "left_m", "rows", "made_by"), "map")
    _number(d["cell_m"], "map.cell_m", 0.01, 2)
    _number(d["front_m"], "map.front_m", -200, 200)
    _number(d["left_m"], "map.left_m", -200, 200)
    _one_of(d["made_by"], MADE_BY, "map.made_by")
    rows = _list(d["rows"], "map.rows", MAX_CELLS)
    if not rows or not all(isinstance(r, str) for r in rows) or not 1 <= len(rows[0]) <= MAX_CELLS or len({len(r) for r in rows}) != 1:
        raise Refused("map.rows must be texts of one length, at most %d" % MAX_CELLS)
    if not set("".join(rows)) <= set(".?#"):
        raise Refused("map.rows may hold only . (clear) ? (unknown) # (blocked)")


def _objects(d):
    _object(d, ("made_by", "list"), "objects")
    _one_of(d["made_by"], MADE_BY, "objects.made_by")
    for o in _list(d["list"], "objects.list", 200):
        _object(o, ("kind", "x", "y", "yaw", "length_m", "width_m"), "an object")
        _one_of(o["kind"], KINDS, "object.kind")
        for k, low, high in (("x", -200, 200), ("y", -200, 200), ("yaw", -7, 7), ("length_m", 0.01, 50), ("width_m", 0.01, 50)):
            _number(o[k], "object." + k, low, high)


def _path(d):
    _object(d, ("points",), "path")
    for p in _list(d["points"], "path.points", 1000):
        if not isinstance(p, list) or len(p) != 2:
            raise Refused("a path point is [x, y]")
        for v in p:
            _number(v, "a path point", -200, 200)


PARTS = {"mode": _mode, "drive": _drive, "chair": _chair, "map": _map, "objects": _objects, "path": _path}


def _no_constant(name):
    raise Refused("%s is not a number" % name)


def parse(line):
    """One line of the feed -> (part, source, age_ms, data). Raises Refused."""
    if len(line) > MAX_LINE:
        raise Refused("the line is longer than %d bytes" % MAX_LINE)
    try:
        d = json.loads(line, parse_constant=_no_constant)
    except Refused:
        raise
    except (ValueError, RecursionError):
        raise Refused("not a JSON line") from None
    _object(d, ("schema", "part", "source", "age_ms", "data"), "the line")
    if d["schema"] != SCHEMA or isinstance(d["schema"], bool):
        raise Refused("schema must be %d" % SCHEMA)
    _one_of(d["part"], tuple(PARTS), "part")
    _one_of(d["source"], SOURCES, "source")
    _number(d["age_ms"], "age_ms", 0, 1e9)
    if d["data"] is not None:           # null: the feeder has nothing for this part
        PARTS[d["part"]](d["data"])
    return d["part"], d["source"], d["age_ms"], d["data"]


class State:
    """The newest line of each part. Ages run on this process's own clock: the feeder's clock is never compared with it."""

    def __init__(self, clock=time.monotonic):
        self._clock, self._lock = clock, threading.Lock()
        self._parts, self._refused, self._why = {}, 0, None

    def take(self, line):
        """True when the line was used. A refused line changes no part: what it should have replaced goes on ageing."""
        try:
            part, source, age_ms, data = parse(line)
        except Refused as e:
            with self._lock:
                self._refused += 1
                self._why = str(e)
            return False
        with self._lock:
            self._parts[part] = (self._clock() - age_ms / 1000, source, data)
        return True

    def view(self):
        with self._lock:
            now = self._clock()
            parts = {n: {"age_ms": round((now - t) * 1000), "source": s, "data": d} for n, (t, s, d) in self._parts.items()}
            return {"schema": SCHEMA, "old_after_ms": OLD_AFTER_MS, "parts": parts,
                    "refused": {"count": self._refused, "last": self._why}}


def read_feed(stream, state):
    """Lines of bytes until the end. A line that is too long is refused and skipped, not collected."""
    while True:
        line = stream.readline(MAX_LINE + 1)
        if not line:
            return
        if len(line) > MAX_LINE:
            while line and not line.endswith(b"\n"):
                line = stream.readline(MAX_LINE)
            state.take(b" " * (MAX_LINE + 1))
        elif line.strip():
            state.take(line)


def serve_socket(path, state):
    """A Unix socket that only this user can open; every connection is a feed of its own."""
    if os.path.lexists(path):
        probe = socket.socket(socket.AF_UNIX)
        try:
            probe.connect(path)
        except ConnectionRefusedError:
            os.unlink(path)              # left over from a display that ended
        else:
            raise SystemExit("display.py: another display listens on %s" % path)
        finally:
            probe.close()
    s = socket.socket(socket.AF_UNIX)
    old = os.umask(0o177)
    try:
        s.bind(path)
    finally:
        os.umask(old)
    s.listen()

    def feed(c):
        with c, c.makefile("rb") as f:
            read_feed(f, state)

    def accept():
        while True:
            c, _ = s.accept()
            threading.Thread(target=feed, args=(c,), daemon=True).start()
    threading.Thread(target=accept, daemon=True).start()


PAGE = Path(__file__).resolve().parent / "page"
FILES = {"/": ("index.html", "text/html"), "/style.css": ("style.css", "text/css"), "/app.js": ("app.js", "text/javascript"),
         "/view.js": ("view.js", "text/javascript")}


def known_host(header):
    """localhost or a bare address. A name could belong to another web page that wants to read this one (DNS rebinding)."""
    name = re.sub(r":\d+$", "", header or "").strip("[]")
    if name == "localhost":
        return True
    try:
        ip_address(name)
        return True
    except ValueError:
        return False


def handler(state):
    class Handler(BaseHTTPRequestHandler):
        server_version, sys_version, timeout = "chariot-display", "", 10

        def do_GET(self):
            if not known_host(self.headers.get("Host")):
                return self.send_error(403)
            if self.path == "/state":
                return self._send(json.dumps(state.view()).encode(), "application/json")
            if self.path in FILES:
                name, kind = FILES[self.path]
                return self._send((PAGE / name).read_bytes(), kind + "; charset=utf-8")
            return self.send_error(404)

        def _send(self, body, kind):
            self.send_response(200)
            for k, v in (("Content-Type", kind), ("Content-Length", str(len(body))), ("Cache-Control", "no-store"),
                         ("X-Content-Type-Options", "nosniff"),
                         ("Content-Security-Policy", "default-src 'none'; script-src 'self'; style-src 'self'; connect-src 'self'; "
                                                     "base-uri 'none'; form-action 'none'; frame-ancestors 'none'")):
                self.send_header(k, v)
            self.end_headers()
            self.wfile.write(body)

        def log_message(self, *_):
            pass
    return Handler


def check(stream):
    good = bad = 0
    for n, line in enumerate(stream, 1):
        if not line.strip():
            continue
        try:
            parse(line)
            good += 1
        except Refused as e:
            bad += 1
            print("line %d: %s" % (n, e))
    print("%d lines good, %d refused" % (good, bad))
    return 1 if bad or not good else 0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--bind", default="127.0.0.1")
    ap.add_argument("--port", type=int, default=8460)
    ap.add_argument("--socket", help="read feeds from this Unix socket instead of standard input")
    ap.add_argument("--check", action="store_true")
    a = ap.parse_args()
    if a.check:
        return check(sys.stdin.buffer)
    state = State()
    server = ThreadingHTTPServer((a.bind, a.port), handler(state))
    server.daemon_threads = True
    if a.socket:
        serve_socket(a.socket, state)
    else:
        threading.Thread(target=read_feed, args=(sys.stdin.buffer, state), daemon=True).start()
    print("display.py: http://%s:%d/" % (a.bind, server.server_address[1]), file=sys.stderr, flush=True)
    if a.bind != "localhost" and not ip_address(a.bind).is_loopback:
        print("display.py: WARNING: no login. Everyone who can reach %s sees this display." % a.bind, file=sys.stderr, flush=True)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    return 0


if __name__ == "__main__":
    sys.exit(main())
