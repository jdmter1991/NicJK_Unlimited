"""workspace.json and the jobs."""
import sys
import threading
import time
import unittest

import test_workspace_data as data
from swtorfx.workspace import Refused, config, jobs


class Config(unittest.TestCase):
    def setUp(self):
        self.world = data.World()
        self.addCleanup(self.world.close)

    def test_what_is_missing_switches_one_thing_off_and_says_why(self):
        self.world.save(problems="gone.sqlite", users="", typo=1)
        c = self.world.config()
        s = {x["name"]: x for x in c.status()}
        self.assertEqual((s["index"]["on"], s["index"]["why"], s["draws"]["on"], s["ability_tool"]["on"]), (True, "", True, True))
        self.assertEqual((s["problems"]["on"], s["problems"]["why"]), (False, "not there: gone.sqlite"))
        self.assertEqual(s["users"]["why"], "not named in workspace.json")
        self.assertEqual(c.unknown, ["typo"])
        with self.assertRaises(Refused) as e:
            c.need("problems")
        self.assertEqual(e.exception.status, 503)

    def test_a_file_that_is_wrong(self):
        for text, code in ((None, "no-config"), ("{", "bad-config"), ('{"format": 2}', "bad-config"), ("[]", "bad-config")):
            f = self.world.work / config.FILE
            f.unlink(missing_ok=True) if text is None else f.write_text(text)
            with self.assertRaises(Refused) as e:
                self.world.config()
            self.assertEqual(e.exception.code, code)

    def test_the_command_takes_digits_only(self):
        c = self.world.config()
        self.assertEqual(c.ability_command("12")["args"], [sys.executable, "tool.py", "12"])
        for bad in ("12 & x", "", "abc", "1" * 21, "\u0661"):
            with self.assertRaises(Refused):
                c.ability_command(bad)

    def test_the_rules_come_from_the_repository(self):
        self.assertTrue(self.world.config().path("rules").endswith("bg_expforce.c"))


class Jobs(unittest.TestCase):
    def setUp(self):
        self.jobs = jobs.Jobs()
        self.addCleanup(self.jobs.close)

    def wait(self, j, *states):
        end = time.time() + 120
        while j.state not in (states or ("done", "failed", "cancelled")) and time.time() < end:
            time.sleep(0.01)
        return j.state

    def test_one_after_the_other_and_the_same_one_once(self):
        go, order = threading.Event(), []
        a = self.jobs.start("a", lambda j: (go.wait(120), order.append("a"))[1])
        b = self.jobs.start("b", lambda j: order.append("b"))
        self.assertIs(self.jobs.start("a", None), a)
        self.assertEqual(self.wait(a, "running"), "running")
        self.assertEqual([x["name"] for x in self.jobs.active()], ["a", "b"])
        go.set()
        self.assertEqual((self.wait(a), self.wait(b), order), ("done", "done", ["a", "b"]))
        self.assertIsNot(self.jobs.start("a", lambda j: 5), a)

    def test_the_same_name_for_something_else(self):
        go = threading.Event()
        a = self.jobs.start("a", lambda j: go.wait(120) and j.progress("on") or 1, "this")
        self.assertIs(self.jobs.start("a", None, "this"), a)
        with self.assertRaises(Refused) as e:
            self.jobs.start("a", None, "that")
        self.assertEqual((e.exception.status, e.exception.code), (409, "busy"))
        self.jobs.cancel(a.id)
        b = self.jobs.start("a", lambda j: 2, "this")                                # the one that was told to stop does not count
        self.assertIsNot(b, a)
        self.assertIs(self.jobs.start("a", None, "this"), b)
        go.set()
        self.assertEqual((self.wait(a), self.wait(b), b.result), ("cancelled", "done", 2))

    def test_result_error_and_end(self):
        def slow(j):
            while True:
                j.progress("still", 0.5)
                time.sleep(0.01)

        def refused(j):
            raise Refused("no such thing")

        def broken(j):
            raise ZeroDivisionError("C:/private/path")
        self.assertEqual((self.wait(j := self.jobs.start("x", lambda j: {"n": 1})), j.as_dict()["result"], j.as_dict()["part"]), ("done", {"n": 1}, 1.0))
        self.assertEqual((self.wait(j := self.jobs.start("y", refused)), j.error), ("failed", "no such thing"))
        err, sys.stderr = sys.stderr, open(self.enterContext(__import__("tempfile").TemporaryDirectory()) + "/err.txt", "w+")
        try:
            self.assertEqual(self.wait(j := self.jobs.start("z", broken)), "failed")
            sys.stderr.seek(0)
            self.assertIn("ZeroDivisionError", sys.stderr.read())
        finally:
            sys.stderr.close()
            sys.stderr = err
        self.assertNotIn("private", j.error)
        j = self.jobs.start("w", slow)
        self.wait(j, "running")
        self.jobs.cancel(j.id)
        self.assertEqual(self.wait(j), "cancelled")
        with self.assertRaises(Refused):
            self.jobs.get("999")

    def test_a_program_ends_with_its_job(self):
        got = []
        j = self.jobs.start("p", lambda j: j.run([sys.executable, "-c", "print('one'); print('zw\u00f6lf'); raise SystemExit(3)"], ".", {**__import__("os").environ, "PYTHONIOENCODING": "utf-8"}, line=got.append))
        self.assertEqual((self.wait(j), j.result, got), ("done", 3, ["one", "zw\u00f6lf"]))
        t = time.time()
        j = self.jobs.start("q", lambda j: j.run([sys.executable, "-c", "import time; print('up', flush=True); time.sleep(600)"], ".", line=got.append))
        while "up" not in got and time.time() - t < 120:
            time.sleep(0.01)
        self.jobs.cancel(j.id)
        self.assertEqual(self.wait(j), "cancelled")
        self.assertLess(time.time() - t, 240)
        j = self.jobs.start("r", lambda j: j.run([sys.executable, "-c", "import time; time.sleep(600)"], ".", seconds=0.3))
        self.assertEqual((self.wait(j), "did not end" in j.error), ("failed", True))


if __name__ == "__main__":
    unittest.main()
