"""The page and its answers over HTTP, for this PC only.

Guard: it listens on 127.0.0.1; Host and Origin must be its own address; a key of 32 random bytes comes once in the address of the first page
and then as a cookie that other sites do not get. No request names a file of the disk: keys, numbers and names have fixed forms, and the
page's own files come from a list made at the start.
"""

from __future__ import annotations

import hmac
import json
import os
import re
import secrets
import socket
import sys
import time
import traceback
import urllib.parse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from typing import Callable, Dict, List, Optional, Tuple

from . import FORMAT, Refused, ability, catalog, config, draft, effect, export, jobs, library, scene

PORTS = range(8830, 8850)
MAX_BODY = 1 << 20
TYPES = {".html": "text/html; charset=utf-8", ".js": "text/javascript; charset=utf-8", ".css": "text/css; charset=utf-8", ".svg": "image/svg+xml"}
CSP = ("default-src 'self'; img-src 'self' blob:; media-src 'self' blob:; object-src 'none'; base-uri 'none'; form-action 'none'; "
       "frame-ancestors 'self' http://127.0.0.1:* http://localhost:*")
ROUTES: List[Tuple[str, "re.Pattern[str]", Callable]] = []


def route(method: str, path: str):
    """{key}: a file of the game, {number}: a record or a job, {name}: something of the library, {event}: a sound."""
    forms = {"key": "[0-9a-f]{16}", "number": "[0-9]{1,20}", "name": "[a-z][a-z0-9_]{0,47}", "event": "[Pp]lay_[A-Za-z0-9_]{1,74}"}
    pattern = re.compile(re.sub(r"\{(\w+)\}", lambda m: f"({forms[m[1]]})", path) + r"\Z")

    def add(f):
        ROUTES.append((method, pattern, f))
        return f
    return add


def hold(folder: str):
    """An open file that says that this work folder is taken; the system frees it when the process ends, however it ends."""
    f = open(os.path.join(folder, "running"), "wb")
    try:
        if os.name == "nt":
            import msvcrt
            msvcrt.locking(f.fileno(), msvcrt.LK_NBLCK, 1)
        else:
            import fcntl
            fcntl.flock(f, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except OSError:
        f.close()
        raise Refused(f"a workspace is running already for {os.path.dirname(os.path.dirname(folder))}: use that one, or end it first", 503, "running") from None
    return f


class App:
    """Everything the answers need. A work folder has one of them at a time: they would write into the same files."""

    def __init__(self, work: str):
        self.config = config.Config(work)
        os.makedirs(self.config.cache, exist_ok=True)
        self.held = hold(self.config.cache)
        self.jobs = jobs.Jobs()
        self.catalog = catalog.Catalog(self.config)
        self.effects = effect.Effects(self.config, self.catalog)
        self.records = ability.Records(self.config, self.catalog)
        self.library = library.Library(self.config, self.catalog)
        self.scenes = scene.Scenes(self.config, self.catalog, self.effects)

    def build_catalog(self) -> jobs.Job:
        return self.jobs.start("catalogue", self.catalog.build)

    def close(self):
        self.jobs.close()
        self.held.close()


class Query(dict):
    def number(self, name: str, default: int, most: int) -> int:
        v = self.get(name, "")
        if v and not re.fullmatch(r"[0-9]{1,9}", v, re.A):
            raise Refused(f"{name} is not a number")
        return min(int(v or default), most)

    def distance(self) -> float:
        """In units of the game, 10 m each."""
        v = self.get("distance", "") or "1"
        if not re.fullmatch(r"[0-9]{1,3}(\.[0-9]{1,3})?", v, re.A) or not 0 < float(v) <= 100:
            raise Refused("the distance is a number up to 100")
        return float(v)


# ---- the answers ----
@route("GET", "/api/status")
def _status(app: App, q: Query, body):
    return {"format": FORMAT, "work": app.config.work, "parts": app.config.status(), "unknown": app.config.unknown, "catalog": app.catalog.status(),
            "jobs": app.jobs.active()}


@route("POST", "/api/catalog")
def _catalog(app, q, body):
    return app.build_catalog().as_dict()


@route("GET", "/api/search")
def _search(app, q, body):
    return app.catalog.search(q.get("q", ""), q.get("kind", ""), q.get("sort", ""), q.number("from", 0, 10 ** 9), q.number("n", 200, 500))


@route("GET", "/api/facets")
def _facets(app, q, body):
    return app.catalog.facets(q.get("kind", ""), q.get("q", ""), q.number("n", 100, 100))


@route("GET", "/api/effect/{key}")
def _effect(app, q, body, key):
    return app.effects.describe(key)


@route("GET", "/api/effect/{key}/raw")
def _raw(app, q, body, key):
    return app.effects.raw(key, q.get("text") == "1")


@route("GET", "/api/effect/{key}/compiled")
def _compiled(app, q, body, key):
    return app.effects.compiled(key)


@route("GET", "/api/effect/{key}/tree")
def _tree(app, q, body, key):
    return app.effects.tree(key)


@route("GET", "/api/effect/{key}/callers")
def _callers(app, q, body, key):
    return app.catalog.callers(key, q.number("n", 200, 1000))


@route("GET", "/api/effect/{key}/scene")
def _scene(app, q, body, key):
    return app.scenes.run(key, scene.Request.of(q))


@route("GET", "/api/picture/{key}")
def _picture(app, q, body, key):
    return app.scenes.picture(key)


@route("GET", "/api/model/{key}")
def _model(app, q, body, key):
    return app.scenes.model(key)


@route("GET", "/api/sound/{event}")
def _sound(app, q, body, event):
    return app.scenes.sound(event)


@route("GET", "/api/abilities")
def _abilities(app, q, body):
    return app.catalog.abilities(q.get("q", ""), q.number("from", 0, 10 ** 9), q.number("n", 200, 500))


@route("GET", "/api/ability/{number}")
def _ability(app, q, body, number):
    return ability.timeline(app.records.read(number, q.get("refresh") == "1"), app.catalog, q.distance())


@route("GET", "/api/rules")
def _rules(app, q, body):
    return draft.Rules.of(app.config).as_dict()


@route("POST", "/api/ability/draft")
def _draft(app, q, body):
    return draft.make(app.config, app.records, app.catalog, body)


@route("POST", "/api/ability/draft/save")
def _draft_save(app, q, body):
    return draft.save(app.config, app.records, app.catalog, body)


@route("GET", "/api/collections")
def _collections(app, q, body):
    return {"collections": app.library.collections(), "views": app.library.views(), "exports": export.kept(app.config)}


@route("POST", "/api/collections")
def _collection_write(app, q, body):
    return app.library.write(body)


@route("GET", "/api/collections/{name}")
def _collection(app, q, body, name):
    return app.library.read(name)


@route("DELETE", "/api/collections/{name}")
def _collection_remove(app, q, body, name):
    return app.library.remove(name)


@route("POST", "/api/views")
def _view_write(app, q, body):
    return app.library.write_view(body)


@route("DELETE", "/api/views/{name}")
def _view_remove(app, q, body, name):
    return app.library.remove_view(name)


@route("POST", "/api/export")
def _export(app, q, body):
    request = export.plan(app.config, app.catalog, app.library, body)
    return app.jobs.start("export " + request["name"], lambda job: export.run(app.config, app.catalog, request, job), json.dumps(request, sort_keys=True)).as_dict()


@route("GET", "/api/job/{number}")
def _job(app, q, body, number):
    return app.jobs.get(number).as_dict()


@route("POST", "/api/job/{number}/cancel")
def _job_cancel(app, q, body, number):
    return app.jobs.cancel(number).as_dict()


# ---- HTTP ----
class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    server_version, sys_version = "swtorfx-workspace", ""
    timeout = 60
    server: "Server"

    def log_message(self, form, *a):
        pass

    def _send(self, status: int, data: bytes, kind: str, headers: Tuple[Tuple[str, str], ...] = ()):
        self.send_response(status)
        for k, v in (("Content-Type", kind), ("Content-Length", str(len(data))), ("Cache-Control", "no-store"), ("X-Content-Type-Options", "nosniff"),
                     ("Referrer-Policy", "no-referrer"), ("Content-Security-Policy", CSP), *headers):
            self.send_header(k, v)
        if self.close_connection:
            self.send_header("Connection", "close")
        self.end_headers()
        self.wfile.write(data)

    def _json(self, status: int, o):
        self._send(status, json.dumps(o, ensure_ascii=False, separators=(",", ":")).encode("utf-8"), "application/json; charset=utf-8")

    def _own(self) -> Tuple[str, ...]:
        return (f"127.0.0.1:{self.server.port}", f"localhost:{self.server.port}")

    def _key_ok(self) -> bool:
        for part in self.headers.get("Cookie", "").split(";"):
            name, _, value = part.strip().partition("=")
            if name == self.server.cookie and hmac.compare_digest(value.encode("latin-1", "replace"), self.server.key.encode()):
                return True
        return False

    def _body(self) -> dict:
        kind = self.headers.get("Content-Type", "").split(";")[0].strip().lower()
        length = self.headers.get("Content-Length", "")
        if self.headers.get("Transfer-Encoding") or not re.fullmatch(r"[0-9]{1,12}", length):
            raise Refused("the length of the request is missing", 411, "no-length")
        if int(length) > MAX_BODY:
            raise Refused(f"the request is larger than {MAX_BODY} bytes", 413, "too-large")
        if kind != "application/json":
            raise Refused("the request has to be application/json", 415, "not-json")
        data = self.rfile.read(int(length))
        self.close_connection = False
        try:
            body = json.loads(data.decode("utf-8") or "{}")
        except (ValueError, RecursionError):
            raise Refused("the request is not JSON", 400, "not-json") from None
        if not isinstance(body, dict):
            raise Refused("the request is not an object", 400, "not-json")
        return body

    def _answer(self):
        method = self.command
        if method != "GET":
            self.close_connection = True            # until the body is read; what is refused before that must not be taken for a new request
        host = self.headers.get("Host", "")
        if host not in self._own():
            raise Refused("this is not the address of the workspace", 403, "bad-host")
        origin = self.headers.get("Origin")
        if (origin is None and method != "GET") or (origin is not None and origin not in ["http://" + h for h in self._own()]):
            raise Refused("the request comes from another page", 403, "bad-origin")
        try:
            url = urllib.parse.urlsplit(self.path)
            q = Query(urllib.parse.parse_qsl(url.query, keep_blank_values=True, max_num_fields=20))
        except ValueError:
            url, q = None, Query()
        if method == "GET" and url and url.path == "/" and hmac.compare_digest(q.get("key", "").encode("utf-8", "replace"), self.server.key.encode()):
            self._send(303, b"", "text/plain", (("Location", "/"), ("Set-Cookie", f"{self.server.cookie}={self.server.key}; HttpOnly; SameSite=Strict; Path=/")))
            return
        if not self._key_ok():
            raise Refused("open the workspace with the address that it printed when it started", 403, "no-key")
        if url is None:
            raise Refused("this address cannot be read, or it asks for more than 20 things", 400, "bad-address")
        if method == "GET" and url.path in self.server.files:
            data, kind = self.server.files[url.path]()
            return self._send(200, data, kind)
        for m, pattern, f in ROUTES:
            hit = pattern.match(url.path) if m == method else None
            if hit:
                got = f(self.server.app, q, self._body() if method == "POST" else None, *hit.groups())
                if isinstance(got, scene.Raw):
                    return self._send(200, got.data, got.kind, (("Content-Encoding", "gzip"),) if got.packed else ())
                return self._json(200, got)
        raise Refused("there is nothing at this address", 404, "not-found")

    def _read_away(self):
        """What is still being sent after a refusal. A connection closed before that takes the answer with it."""
        end, left = time.monotonic() + 2, 4 * MAX_BODY
        try:
            self.connection.shutdown(socket.SHUT_WR)
            self.connection.settimeout(1)
            while left > 0 and time.monotonic() < end:
                d = self.connection.recv(65536)
                if not d:
                    break
                left -= len(d)
        except OSError:
            pass

    def _do(self):
        try:
            self._answer()
        except Refused as e:
            self._json(e.status, {"error": str(e), "code": e.code})
            if self.close_connection:
                self._read_away()
        except (ConnectionError, socket.timeout):
            self.close_connection = True
        except Exception as e:
            traceback.print_exc(file=sys.stderr)
            self.close_connection = True
            self._json(500, {"error": f"an error in the workspace ({type(e).__name__}); its console has the details", "code": "internal"})

    do_GET = do_POST = do_DELETE = _do


def web_files(folder: str) -> Dict[str, Callable[[], Tuple[bytes, str]]]:
    """address -> reader. The list is made once; the files are read anew each time, so that a change of the page needs no new start."""
    def reader(path: str, kind: str):
        def read():
            with open(path, "rb") as f:
                return f.read(), kind
        return read
    out = {"/" + n: reader(os.path.join(folder, n), TYPES[os.path.splitext(n)[1]]) for n in os.listdir(folder) if os.path.splitext(n)[1] in TYPES}
    out["/"] = out["/index.html"]
    return out


class Server(ThreadingHTTPServer):
    daemon_threads = True
    allow_reuse_address = False                     # (on Windows it would let two programs have the same port)
    request_queue_size = 64

    def __init__(self, app: App, port: Optional[int] = None):
        for p in ([port] if port is not None else PORTS):
            try:
                super().__init__(("127.0.0.1", p), Handler)
                break
            except OSError:
                if p == (PORTS[-1] if port is None else port):
                    raise Refused(f"port {port} is taken" if port is not None else f"the ports {PORTS[0]} to {PORTS[-1]} are all taken", 503, "no-port") from None
        self.app, self.port = app, self.server_address[1]
        self.key, self.cookie = secrets.token_urlsafe(32), f"swfxws_{self.port}"
        self.files = web_files(os.path.join(config.HERE, "web"))

    def server_bind(self):
        if hasattr(socket, "SO_EXCLUSIVEADDRUSE"):
            self.socket.setsockopt(socket.SOL_SOCKET, socket.SO_EXCLUSIVEADDRUSE, 1)
        super().server_bind()

    def handle_error(self, request, client_address):
        if not isinstance(sys.exc_info()[1], (ConnectionError, socket.timeout)):
            super().handle_error(request, client_address)

    @property
    def address(self) -> str:
        return f"http://127.0.0.1:{self.port}/?key={self.key}"
