"""python3 -m unittest discover -s web/test : the feed's rules, the ages, and what the server answers to whom."""
import copy
import http.client
import io
import json
import os
import socket
import stat
import subprocess
import sys
import tempfile
import threading
import time
import unittest
from pathlib import Path

WEB = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(WEB))
import display  # noqa: E402

GOOD = {
    "mode": {"name": "handed_over", "reason": "crossing"},
    "drive": {"level": "DEFENSIVE", "reason": "camera_lost:front_left"},
    "chair": {"speed_mps": -0.2, "front_m": 0.8, "rear_m": 0.2, "half_width_m": 0.3},
    "map": {"cell_m": 0.1, "front_m": 1, "left_m": 0.1, "rows": [".?", "#."], "made_by": "depth"},
    "objects": {"made_by": "simulator", "list": [{"kind": "person", "x": 1, "y": -1, "yaw": 0, "length_m": 0.5, "width_m": 0.5}]},
    "path": {"points": [[0, 0], [1, 0.1]]},
}


def line(name, data="good", **change):
    d = {"schema": 1, "part": name, "source": "simulation", "age_ms": 0, "data": GOOD[name] if data == "good" else data}
    d.update(change)
    return json.dumps(d).encode()


class Feed(unittest.TestCase):
    def test_good_lines(self):
        for part in GOOD:
            self.assertEqual(display.parse(line(part))[3], GOOD[part])
            self.assertIsNone(display.parse(line(part, None))[3])
        self.assertEqual(set(GOOD), set(display.PARTS))

    def test_refused_lines(self):
        def changed(part, **kv):
            return line(part, {**copy.deepcopy(GOOD[part]), **kv})
        person = GOOD["objects"]["list"][0]
        bad = {
            "not JSON": b"{", "not text": b"\xff\xfe", "a list": b"[]", "deep": b"[" * 100000,
            "schema 2": line("mode", schema=2), "schema true": line("mode", schema=True), "a real chair": line("mode", source="chair"),
            "unknown part": line("mode", part="lanes"), "part as a list": line("mode", part=["mode"]), "from the future": line("mode", age_ms=-1),
            "NaN": line("mode", age_ms=float("nan")), "1e999": line("mode", age_ms=0).replace(b'"age_ms": 0', b'"age_ms": 1e999'),
            "an extra key": line("mode", extra=1), "no reason key": line("mode", {"name": "manual"}),
            "unknown mode": changed("mode", name="auto"), "a reason with markup": changed("mode", reason="<b>x</b>"),
            "level in small letters": changed("drive", level="stop"), "speed as text": changed("chair", speed_mps="1"),
            "speed true": changed("chair", speed_mps=True), "no outline": changed("chair", front_m=0),
            "uneven rows": changed("map", rows=["..", "."]), "no rows": changed("map", rows=[]), "empty rows": changed("map", rows=[""]),
            "unknown cell": changed("map", rows=["x"]), "too many rows": changed("map", rows=["."] * 401), "cell 0": changed("map", cell_m=0),
            "made by nobody": changed("map", made_by="camera"), "a car kind": changed("objects", list=[{**person, "kind": "car"}]),
            "a point of three": changed("path", points=[[1, 2, 3]]), "far away": changed("path", points=[[1e6, 0]]),
            "too long": b" " * (display.MAX_LINE + 1),
        }
        for name, text in bad.items():
            with self.subTest(name), self.assertRaises(display.Refused):
                display.parse(text)

    def test_ages_and_refusals(self):
        now = [100.0]
        s = display.State(lambda: now[0])
        self.assertTrue(s.take(line("mode", age_ms=250)))
        now[0] += 2
        self.assertFalse(s.take(line("mode", age_ms=-5)))
        v = s.view()
        self.assertEqual(v["parts"]["mode"], {"age_ms": 2250, "source": "simulation", "data": GOOD["mode"]})
        self.assertEqual(v["refused"]["count"], 1)
        self.assertEqual(set(v["parts"]), {"mode"})

    def test_a_long_line_is_skipped_and_the_next_one_read(self):
        s = display.State()
        display.read_feed(io.BytesIO(b"x" * (2 * display.MAX_LINE + 7) + b"\n\n" + line("drive") + b"\n"), s)
        self.assertEqual((s.view()["refused"]["count"], set(s.view()["parts"])), (1, {"drive"}))

    def test_the_example_is_a_good_feed(self):
        text = subprocess.run([sys.executable, WEB / "example.py", "--once"], capture_output=True, check=True).stdout
        parsed = [display.parse(row) for row in text.splitlines()]
        self.assertEqual({p[0] for p in parsed}, set(display.PARTS))
        self.assertEqual({p[1] for p in parsed}, {"example"})
        modes = [p[3]["name"] for p in parsed if p[0] == "mode"]
        self.assertEqual(set(modes), set(display.MODES))


class Server(unittest.TestCase):
    def setUp(self):
        self.state = display.State()
        self.server = display.ThreadingHTTPServer(("127.0.0.1", 0), display.handler(self.state))
        self.server.daemon_threads = True
        threading.Thread(target=self.server.serve_forever, daemon=True).start()
        self.addCleanup(self.server.server_close)
        self.addCleanup(self.server.shutdown)

    def ask(self, path, method="GET", host="127.0.0.1:1"):
        c = http.client.HTTPConnection("127.0.0.1", self.server.server_address[1], timeout=5)
        c.request(method, path, headers={"Host": host})
        r = c.getresponse()
        body = r.read()
        c.close()
        return r, body

    def test_page_and_state(self):
        self.state.take(line("map"))
        r, body = self.ask("/state")
        self.assertEqual((r.status, json.loads(body)["parts"]["map"]["data"]), (200, GOOD["map"]))
        for path in display.FILES:
            r, body = self.ask(path)
            self.assertEqual(r.status, 200)
            self.assertGreater(len(body), 100)
            self.assertIn("default-src 'none'", r.getheader("Content-Security-Policy"))
            self.assertEqual(r.getheader("Cache-Control"), "no-store")

    def test_it_only_answers_get_and_only_its_own_files(self):
        for method in ("POST", "PUT", "DELETE"):
            self.assertEqual(self.ask("/state", method)[0].status, 501)
        for path in ("/../display.py", "/page/index.html", "/%2e%2e/display.py", "/state?x", "/example.py"):
            self.assertEqual(self.ask(path)[0].status, 404)

    def test_a_foreign_name_is_refused(self):
        for host, status in (("localhost:8460", 200), ("[::1]:8460", 200), ("192.0.2.7", 200), ("evil.example", 403), ("", 403), ("localhost.evil.example", 403)):
            self.assertEqual(self.ask("/state", host=host)[0].status, status, host)


class Program(unittest.TestCase):
    def test_loopback_by_default_and_socket_for_two_feeders(self):
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, "feed")
            left_over = socket.socket(socket.AF_UNIX)
            left_over.bind(path)
            left_over.close()
            p = subprocess.Popen([sys.executable, WEB / "display.py", "--port", "0", "--socket", path], stderr=subprocess.PIPE, text=True)
            try:
                url = p.stderr.readline().split()[-1]
                self.assertTrue(url.startswith("http://127.0.0.1:"), url)
                self.assertEqual(stat.S_IMODE(os.stat(path).st_mode), 0o600)
                feeders = [socket.socket(socket.AF_UNIX) for _ in range(2)]
                for f, part in zip(feeders, ("mode", "map")):
                    f.connect(path)
                    f.sendall(line(part) + b"\n")
                for _ in range(50):
                    c = http.client.HTTPConnection("127.0.0.1", int(url.rstrip("/").rsplit(":", 1)[1]), timeout=5)
                    c.request("GET", "/state")
                    parts = json.loads(c.getresponse().read())["parts"]
                    c.close()
                    if len(parts) == 2:
                        break
                    time.sleep(0.1)
                self.assertEqual(set(parts), {"mode", "map"})
                second = subprocess.run([sys.executable, WEB / "display.py", "--port", "0", "--socket", path], capture_output=True, text=True, timeout=20)
                self.assertNotEqual(second.returncode, 0)
                self.assertIn("another display", second.stderr)
                for f in feeders:
                    f.close()
            finally:
                p.terminate()
                p.wait()
                p.stderr.close()

    def test_check(self):
        def run(text):
            return subprocess.run([sys.executable, WEB / "display.py", "--check"], input=text, capture_output=True)
        self.assertEqual(run(line("mode") + b"\n").returncode, 0)
        r = run(line("mode") + b"\n{}\n")
        self.assertEqual(r.returncode, 1)
        self.assertIn(b"line 2:", r.stdout)
        self.assertEqual(run(b"").returncode, 1, "an empty feed is not a good one")


if __name__ == "__main__":
    unittest.main()
