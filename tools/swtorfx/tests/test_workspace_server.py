"""The guard of the workspace's server and its answers, over real connections to a made-up world."""
import concurrent.futures
import http.client
import json
import os
import pathlib
import re
import subprocess
import sys
import threading
import time
import unittest
from unittest import mock

import test_workspace_data as data
from swtorfx.workspace import Refused, server


class Server(data.Case):
    @classmethod
    def setUpClass(cls):
        super().setUpClass()
        cls.web = server.Server(cls.app, 0)
        cls.thread = threading.Thread(target=cls.web.serve_forever, kwargs={"poll_interval": 0.05}, daemon=True)
        cls.thread.start()

    @classmethod
    def tearDownClass(cls):
        cls.web.shutdown()
        cls.web.server_close()
        super().tearDownClass()

    def ask(self, method, path, body=None, key=True, **headers):
        """(status, headers, body) with the headers a browser sends; a header given as None is left out."""
        h = {"Host": f"127.0.0.1:{self.web.port}", "Cookie": f"other=1; {self.web.cookie}={self.web.key}" if key else None}
        if method != "GET":
            h["Origin"] = f"http://127.0.0.1:{self.web.port}"
        if body is not None:
            body = body if isinstance(body, bytes) else json.dumps(body).encode()
            h.update({"Content-Type": "application/json", "Content-Length": str(len(body))})
        h.update({k.replace("_", "-"): v for k, v in headers.items()})
        c = http.client.HTTPConnection("127.0.0.1", self.web.port, timeout=120)
        try:
            c.putrequest(method, path, skip_host=True, skip_accept_encoding=True)
            for k, v in h.items():
                if v is not None:
                    c.putheader(k, v)
            c.endheaders(body)
            r = c.getresponse()
            return r.status, r.headers, r.read()
        finally:
            c.close()

    def code(self, *a, **kw):
        status, _, d = self.ask(*a, **kw)
        return status, json.loads(d)["code"]

    def ok(self, path, body=None, method=None):
        status, _, d = self.ask(method or ("GET" if body is None else "POST"), path, body)
        self.assertEqual(status, 200, d[:300])
        return json.loads(d)

    # ---- the guard ----
    def test_only_its_own_address(self):
        port = self.web.port
        self.assertEqual(self.ask("GET", "/api/status", Host=f"localhost:{port}")[0], 200)
        for host in (None, "", "evil.example", f"evil.example:{port}", f"127.0.0.1:{port + 1}", "127.0.0.1", f"127.0.0.1:{port}.evil.example"):
            self.assertEqual(self.code("GET", "/api/status", Host=host), (403, "bad-host"), host)
        for origin in ("null", "http://evil.example", f"http://127.0.0.1:{port + 1}", f"https://127.0.0.1:{port}"):
            self.assertEqual(self.code("GET", "/api/status", Origin=origin), (403, "bad-origin"), origin)
            self.assertEqual(self.code("POST", "/api/catalog", {}, Origin=origin), (403, "bad-origin"), origin)
        self.assertEqual(self.code("POST", "/api/catalog", {}, Origin=None), (403, "bad-origin"))
        self.assertEqual(self.code("DELETE", "/api/views/x", Origin=None), (403, "bad-origin"))
        self.assertEqual(self.web.socket.getsockname()[0], "127.0.0.1")

    def test_the_key(self):
        self.assertGreaterEqual(len(self.web.key), 43)
        for cookie in (None, "", f"{self.web.cookie}=", f"{self.web.cookie}=wrong", f"swfxws_1={self.web.key}", f"{self.web.cookie}={self.web.key}x", f"{self.web.cookie}=\u00e9"):
            for path in ("/", "/app.js", "/api/status", "/?key=wrong", "/?key=%C3%A9", f"/api/status?key={self.web.key}"):
                self.assertEqual(self.code("GET", path, Cookie=cookie), (403, "no-key"), (cookie, path))
        status, h, d = self.ask("GET", self.web.address.partition(str(self.web.port))[2], key=False)
        self.assertEqual((status, h["Location"], d), (303, "/", b""))
        self.assertEqual(h["Set-Cookie"], f"{self.web.cookie}={self.web.key}; HttpOnly; SameSite=Strict; Path=/")
        status, h, d = self.ask("GET", "/")
        self.assertEqual((status, h["Content-Type"], b"<main" in d), (200, "text/html; charset=utf-8", True))
        self.assertIn("default-src 'self'", h["Content-Security-Policy"])
        self.assertEqual((h["X-Content-Type-Options"], h["Cache-Control"], h["Referrer-Policy"]), ("nosniff", "no-store", "no-referrer"))

    def test_an_address_that_cannot_be_read(self):
        many = "/api/search?" + "&".join(f"a{n}=1" for n in range(30))
        for path in (many, "http://[x/"):
            self.assertEqual(self.code("GET", path), (400, "bad-address"), path)
            self.assertEqual(self.code("GET", path, key=False), (403, "no-key"), path)

    def test_bodies(self):
        self.assertEqual(self.code("POST", "/api/views", b"{}" + b" " * server.MAX_BODY), (413, "too-large"))
        self.assertEqual(self.code("POST", "/api/views", b"{}", Content_Type="text/plain"), (415, "not-json"))
        self.assertEqual(self.code("POST", "/api/views", b"{}", Content_Type="application/x-www-form-urlencoded"), (415, "not-json"))
        self.assertEqual(self.code("POST", "/api/views"), (411, "no-length"))
        self.assertEqual(self.code("POST", "/api/views", b"{}", Content_Length="-1"), (411, "no-length"))
        for bad in (b"{", b"[]", b"1", b"\xff\xfe", b"[" * 100000):
            self.assertEqual(self.code("POST", "/api/views", bad), (400, "not-json"), bad[:9])

    def test_no_address_names_a_file(self):
        for path in ("/../config.py", "/%2e%2e/config.py", "/..%2fconfig.py", "/web/app.js", "/app.js/", "/\\app.js", "/workspace.json", "/C:/windows/win.ini", "/api", "/api/effect/", "/api/effect/../status",
                     "/api/effect/28AE36CD6DFA184F", "/api/effect/28ae36cd6dfa184", "/api/effect/28ae36cd6dfa184f0", "/api/ability/12a", "/api/ability/-1", "/api/ability/" + "1" * 21, "/api/collections/..", "/api/collections/a%2fb",
                     "/api/collections/A", "/api/collections/1a", "/api/collections/" + "a" * 49, "/api/effect/28ae36cd6dfa184f%0a", "/api/job/x"):
            self.assertEqual(self.code("GET", path), (404, "not-found"), path)
        self.assertEqual(self.code("DELETE", "/api/status"), (404, "not-found"))
        self.assertEqual(self.ask("PUT", "/api/status", {})[0], 501)

    def test_a_refused_request_ends_its_connection(self):
        # else its body would be read as the next request
        c = http.client.HTTPConnection("127.0.0.1", self.web.port, timeout=120)
        c.request("POST", "/api/views", b"GET /api/status HTTP/1.1\r\n\r\n", {"Origin": "http://evil.example"})
        r = c.getresponse()
        self.assertEqual((r.status, r.headers["Connection"]), (403, "close"))
        c.close()

    def test_a_port_that_is_taken(self):
        with self.assertRaises(Refused):
            server.Server(self.app, self.web.port)

    # ---- the answers ----
    def test_every_answer(self):
        k, n = data.key(data.STORM), data.ABILITY
        s = self.ok("/api/status")
        self.assertEqual((s["catalog"]["state"], s["catalog"]["build"], s["format"]), ("ready", data.BUILD, 1))
        private = json.dumps(str(self.world.work))[1:-1]
        made = [self.ok("/api/collections", {"name": "mine", "items": [{"effect": k, "alias": "storm"}, {"ability": n}]}), self.ok("/api/views", {"name": "view", "address": "#area=effects&q=storm"}),
                self.ok("/api/ability/draft", {"record": n, "id": "my_storm"}), self.ok("/api/ability/draft/save", {"record": n, "id": "my_storm"})]
        got = {p: self.ok(p) for p in ("/api/search?q=storm", "/api/facets?kind=bone", f"/api/effect/{k}", f"/api/effect/{k}/raw", f"/api/effect/{k}/raw?text=1", f"/api/effect/{k}/compiled", f"/api/effect/{k}/tree",
                                       f"/api/effect/{k}/callers", "/api/abilities?q=storm", f"/api/ability/{n}", f"/api/ability/{n}?distance=3.5", "/api/rules", "/api/collections", "/api/collections/mine")}
        loose = self.ok("/api/effect/" + data.key(data.LOOSE))
        self.assertEqual(loose["archive"], "loose")
        for path, o in [*got.items(), *enumerate(made), ("loose", loose)]:
            t = json.dumps(o, ensure_ascii=False)
            self.assertNotIn("private work", t, path)
            self.assertNotIn(private, t, path)
            for x in re.findall(r"(?<![\w.\"-])\d{16,}(?![\w.\"])", re.sub(r'"(?:[^"\\]|\\.)*"', '""', t)):
                self.fail(f"{path}: {x} is more than a page's numbers can hold")
        self.assertEqual(got[f"/api/ability/{n}?distance=3.5"]["distance"], 3.5)
        self.assertEqual(self.ok("/api/collections/mine", method="DELETE")["removed"], "mine")
        self.assertEqual(self.ok("/api/views/view", method="DELETE")["removed"], "view")
        self.assertEqual(self.code("GET", "/api/collections/mine"), (404, "not-found"))

    def test_what_is_refused(self):
        k = data.key(data.STORM)
        for path, status, code in (("/api/search?q=nokey:1", 400, "bad-search"), ("/api/search?n=x", 400, "bad-request"), ("/api/search?sort=x", 400, "bad-request"), ("/api/facets?kind=x", 400, "bad-request"),
                                   ("/api/effect/0000000000000000", 404, "no-effect"), (f"/api/effect/{data.key(data.BIT)}/compiled", 400, "not-an-effect"), ("/api/ability/12", 404, "no-ability"),
                                   (f"/api/ability/{data.ABILITY}?distance=1e9", 400, "bad-request"), (f"/api/ability/{data.ABILITY}?distance=0", 400, "bad-request"), ("/api/job/999", 404, "no-job")):
            self.assertEqual(self.code("GET", path), (status, code), path)
        self.assertEqual(self.code("POST", "/api/export", {"name": "x", "items": [{"effect": k}]}), (503, "switched-off"))        # (no "assets" here)

    def test_one_package_at_a_time_of_one_name(self):
        """What is asked for with the name of a package that is being made is never answered with that one."""
        go, asked = threading.Event(), []

        def run(config, cat, request, job):
            asked.append([p for p, *_ in request["effects"]])
            go.wait(120)
            job.progress("on")
            return {}
        want = lambda p, **more: {"name": "same", "items": [{"effect": data.key(p)}], **more}
        (self.world.work / "assets").mkdir()
        with mock.patch.dict(self.app.config.values, assets="assets"), mock.patch.object(server.export, "run", run):
            a = self.ok("/api/export", want(data.STORM))
            self.assertEqual(self.ok("/api/export", want(data.STORM))["id"], a["id"])
            for other in (want(data.DUST), want(data.STORM, sounds=False)):
                self.assertEqual(self.code("POST", "/api/export", other), (409, "busy"))
            self.ok(f"/api/job/{a['id']}/cancel", {})
            b = self.ok("/api/export", want(data.STORM))
            self.assertNotEqual(b["id"], a["id"])
            go.set()
            end = time.time() + 120
            while (j := self.ok("/api/job/" + b["id"]))["state"] in ("waiting", "running") and time.time() < end:
                time.sleep(0.02)
        self.assertEqual((self.ok("/api/job/" + a["id"])["state"], j["state"], asked), ("cancelled", "done", [[data.STORM], [data.STORM]]))

    def test_a_second_workspace_for_the_same_folder(self):
        with self.assertRaises(Refused) as e:
            server.App(str(self.world.work))
        self.assertEqual(e.exception.code, "running")

    def test_an_error_keeps_its_details_to_the_console(self):
        def broken(*a):
            raise KeyError(str(self.world.work))
        said = []
        with mock.patch.object(self.app.effects, "tree", broken), mock.patch.object(server.traceback, "print_exc", lambda **kw: said.append(1)):
            status, _, d = self.ask("GET", f"/api/effect/{data.key(data.STORM)}/tree")
        self.assertEqual((status, json.loads(d)["code"], b"private" in d, said), (500, "internal", False, [1]))

    def test_many_at_once(self):
        paths = [f"/api/effect/{data.key(p)}{x}" for p in (data.STORM, data.STRIKE, data.BLAST, data.BIT) for x in ("", "/tree", "/callers", "/raw")] + ["/api/search?q=storm"] * 4
        with concurrent.futures.ThreadPoolExecutor(20) as ex:
            self.assertEqual([r[0] for r in ex.map(lambda p: self.ask("GET", p), paths)], [200] * 20)

    def test_a_new_catalogue_as_a_job(self):
        j = self.ok("/api/catalog", {})
        end = time.time() + 30
        while (j := self.ok("/api/job/" + j["id"]))["state"] in ("waiting", "running") and time.time() < end:
            self.assertLess(self.ask("GET", "/api/search?q=storm")[0], 300)         # the old one goes on
            time.sleep(0.02)
        self.assertEqual((j["state"], j["error"], j["result"]["items"]), ("done", "", len(data.FILES) + 1))
        self.assertTrue(self.ok("/api/search?q=storm")["total"])


class Program(unittest.TestCase):
    def test_starts_says_its_address_and_ends_with_its_input(self):
        world = data.World()
        self.addCleanup(world.close)
        env = {**os.environ, "PYTHONPATH": str(pathlib.Path(__file__).resolve().parents[2]), "PYTHONDONTWRITEBYTECODE": "1"}
        run = lambda *a: subprocess.Popen([sys.executable, "-m", "swtorfx.workspace", *a], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=env, text=True)
        p = run("--work", str(world.work), "--port", "0", "--no-open", "--with-parent")
        try:
            word, address = p.stdout.readline().split()
            self.assertEqual(word, "READY")
            port = int(re.fullmatch(r"http://127\.0\.0\.1:(\d+)/\?key=[\w-]{43,}", address)[1])
            c = http.client.HTTPConnection("127.0.0.1", port, timeout=120)
            c.request("GET", "/")
            self.assertEqual(c.getresponse().status, 403)
            c.close()
            p.stdin.close()
            self.assertEqual(p.wait(120), 0, p.stderr.read())
        finally:
            p.kill()
            p.wait()
            p.stdout.close()
            p.stderr.close()
        p = run("--work", str(world.work / "nothing"), "--no-open")
        out, err = p.communicate(timeout=120)
        self.assertEqual((p.returncode, out, "there is no workspace.json" in err), (1, "", True))
        for port in ("70000", "-1", "x"):
            p = run("--work", str(world.work), "--port", port, "--no-open")
            out, err = p.communicate(timeout=120)
            self.assertEqual((p.returncode, out, "a port is a number from 0 to 65535" in err, "Traceback" in err), (2, "", True, False), port)


if __name__ == "__main__":
    unittest.main()
