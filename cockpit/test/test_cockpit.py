import http.client
import json
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import cockpit as c  # noqa: E402


class Rules(unittest.TestCase):
    def setUp(self):
        self.t = 100.0
        self.c = c.Cockpit("ABCD2345", clock=lambda: self.t)
        self.c.picture("egg", 1, self.t, b"x")
        self.token, _ = self.c.take("abcd2345")

    def push(self, n, forward=1.0, button=False, seen=1, token=None):
        return self.c.push(token or self.token, dict(n=n, forward=forward, right=0.0, button=button, seen=seen))

    def test_a_push_is_a_wish(self):
        self.assertIsNone(self.push(1))
        self.assertEqual(self.c.wish(), (1.0, 0.0, False, None))

    def test_silence_is_letting_go(self):
        self.push(1)
        self.t += 0.29
        self.assertEqual(self.c.wish().forward, 1.0)
        self.t += 0.02
        self.assertEqual(self.c.wish()[:2], (0.0, 0.0))
        self.assertIn("joystick", self.c.wish().why)

    def test_one_driver(self):
        self.push(1)
        self.assertEqual(self.c.take("ABCD2345"), (None, "someone else drives"))
        self.assertEqual(self.push(2, token="another"), "not the driver")
        self.t += c.LEASE + 0.1
        self.assertIsNotNone(self.c.take("ABCD2345")[0])
        self.assertEqual(self.push(3), "not the driver")

    def test_the_code(self):
        self.c.leave(self.token)
        for _ in range(c.WRONG):
            self.assertEqual(self.c.take("WRONG")[1], "wrong code")
        self.assertIn("too many", self.c.take("ABCD2345")[1])
        self.t += 61
        self.assertIsNotNone(self.c.take("ABCD2345")[0])

    def test_an_old_picture_is_not_driven_by(self):
        self.t += 0.9
        self.push(1)
        self.assertEqual(self.c.wish().forward, 1.0)
        self.t += 0.2
        self.push(2)
        self.assertEqual(self.c.wish(), (0.0, 0.0, False, "the picture is old"))

    def test_a_page_not_in_front_is_no_wish_and_keeps_the_seat_a_while(self):
        self.push(1)
        n = 1
        for _ in range(30):
            n, self.t = n + 1, self.t + 1.0
            self.c.push(self.token, dict(n=n, forward=1, right=0, button=True, away=True))
            self.assertIn("front", self.c.wish().why)
        self.assertEqual(self.c.take("ABCD2345"), (None, "someone else drives"))
        for _ in range(35):
            n, self.t = n + 1, self.t + 1.0
            self.c.push(self.token, dict(n=n, forward=1, right=0, button=True, away=True))
            self.c.wish()
        self.assertIsNotNone(self.c.take("ABCD2345")[0])

    def test_no_message_is_lost_between_two_steps(self):
        for n in range(1, 5):
            self.push(n, button=n == 2)
            self.t += 0.02
        got = self.c.wishes()
        self.assertEqual([w.button for _, w in got], [False, True, False, False, False])
        self.assertEqual(len(self.c.wishes()), 1)

    def test_no_picture_seen_no_wish(self):
        self.push(1, seen=999)
        self.assertEqual(self.c.wish().forward, 0.0)

    def test_a_late_message_does_not_replace_a_newer_one(self):
        self.push(5, forward=0.0)
        self.assertEqual(self.push(4), "late")
        self.assertEqual(self.c.wish().forward, 0.0)

    def test_horn_and_light_are_the_drivers(self):
        self.assertFalse(self.c.sound("another"))
        self.assertFalse(self.c.sound(None))
        self.assertEqual(self.c.lamp("another", "on"), "not the driver")
        self.assertEqual((self.c.horn, self.c.light), (0, "auto"))
        self.assertTrue(self.c.sound(self.token))
        self.assertIsNone(self.c.lamp(self.token, "on"))
        for wrong in ("bright", None, [], 1):
            self.assertEqual(self.c.lamp(self.token, wrong), "not a light")
        self.assertEqual((self.c.horn, self.c.light), (1, "on"))
        self.c.leave(self.token)
        self.assertFalse(self.c.sound(self.token))

    def test_bad_messages(self):
        for m in ({}, dict(n=1, forward=float("nan"), right=0, button=False), dict(n=1, forward=1, right=0, button="no")):
            self.assertEqual(self.c.push(self.token, m), "not a stick message")


class Http(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.c = c.Cockpit("ABCD2345", self.dir.name + "/log.jsonl")
        self.server = c.serve(self.c, 0)
        self.port = self.server.server_address[1]

    def tearDown(self):
        self.server.shutdown()
        self.server.server_close()
        self.c.file.close()
        self.dir.cleanup()

    def ask(self, method, path, body=None, **head):
        h = http.client.HTTPConnection("127.0.0.1", self.port, timeout=5)
        h.request(method, path, None if body is None else json.dumps(body), {k.replace("_", "-"): v for k, v in head.items()})
        r = h.getresponse()
        out = r.status, r.read()
        h.close()
        return out

    def test_it_listens_on_this_machine_only(self):
        self.assertEqual(self.server.server_address[0], "127.0.0.1")

    def test_other_pages_are_refused(self):
        j = {"Content_Type": "application/json"}
        self.assertEqual(self.ask("GET", "/state", Host="evil.example")[0], 403)
        self.assertEqual(self.ask("POST", "/drive", dict(code="ABCD2345"), Origin="http://evil.example", **j)[0], 403)
        self.assertEqual(self.ask("POST", "/drive", dict(code="ABCD2345"), Content_Type="text/plain")[0], 403)
        self.assertEqual(self.ask("POST", "/drive", dict(code="ABCD2345"), **j)[0], 200)

    def test_watching_is_open_driving_is_not(self):
        self.c.picture("egg", 7, self.c.clock(), b"jpeg")
        self.assertEqual(self.ask("GET", "/picture/egg?after=6"), (200, b"jpeg"))
        self.assertEqual(self.ask("GET", "/")[0], 200)
        self.assertEqual(self.ask("POST", "/drive", dict(code="x"), Content_Type="application/json")[0], 403)
        self.assertEqual(self.ask("POST", "/stick", dict(n=1, forward=1, right=0, button=False), Content_Type="application/json")[0], 403)

    def test_the_horn_needs_the_code(self):
        j = {"Content_Type": "application/json"}
        for path, m in (("/horn", {}), ("/light", dict(light="on"))):
            self.assertEqual(self.ask("POST", path, m, **j)[0], 403)
        token = json.loads(self.ask("POST", "/drive", dict(code="ABCD2345"), **j)[1])["token"]
        for path, m in (("/horn", {}), ("/light", dict(light="on"))):
            self.assertEqual(self.ask("POST", path, m, X_Driver=token, **j)[0], 200)
        self.assertEqual(self.c.horn, 1)
        self.c.status(speed=0.0, signals=dict(left=True))
        s = json.loads(self.ask("GET", "/state")[1])
        self.assertEqual((s["light"], s["signals"]), ("on", dict(left=True)))
        self.assertEqual(self.ask("GET", "/signals.js")[0], 200)

    def test_an_old_picture_is_given_only_when_no_other_comes_and_says_its_age(self):
        self.c.picture("egg", 7, self.c.clock() - 5, b"old")
        number, age, jpeg = self.c.newest("egg", -1, 0.1)
        self.assertEqual((number, jpeg), (7, b"old"))
        self.assertGreater(age, 5)

    def test_the_log_never_holds_the_code(self):
        token = json.loads(self.ask("POST", "/drive", dict(code="ABCD2345"), Content_Type="application/json")[1])["token"]
        log = self.ask("GET", "/log")[1].decode()
        self.assertIn("takes the stick", log)
        self.assertNotIn("ABCD2345", log)
        self.assertNotIn(token, log)


if __name__ == "__main__":
    unittest.main()
