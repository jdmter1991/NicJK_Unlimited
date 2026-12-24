"""The page of the workspace in a real browser, with a made-up world: clicks, words, dialogs, and that nothing of the game becomes HTML.

python tools/swtorfx/tests/workspace_page.py        needs an installed Edge or Chrome; BROWSER=<path> takes another one.
It is not found by "unittest discover" on purpose: it starts a browser. The browser is spoken to over its debugging port on 127.0.0.1.
"""
import base64
import contextlib
import http.client
import json
import os
import re
import socket
import struct
import subprocess
import tempfile
import threading
import time
import unittest
from unittest import mock

import numpy as np

import test_workspace_data as data
import test_workspace_scene as scenes
from swtorfx import model
from swtorfx.workspace import export, scene, server

PLACES = [os.environ.get("BROWSER", "")] + [os.path.join(os.environ.get(root, ""), exe) for root in ("ProgramFiles(x86)", "ProgramFiles", "LOCALAPPDATA")
                                            for exe in (r"Microsoft\Edge\Application\msedge.exe", r"Google\Chrome\Application\chrome.exe")]
PIXEL = model.png(np.ones((1, 1, 4)), False)                                          # a white one
EXE = next((p for p in PLACES if p and os.path.isfile(p)), "")


class Browser:
    """A headless browser of its own, with one page."""

    def __init__(self, folder: str, width: int = 1280, height: int = 720, dark: bool = True):
        self.process = subprocess.Popen([EXE, "--headless=new", "--disable-gpu", "--hide-scrollbars", "--no-first-run", "--no-default-browser-check", "--disable-extensions", "--disable-sync", "--disable-background-networking",
                                         "--disable-component-update", "--remote-debugging-port=0", f"--user-data-dir={folder}", f"--window-size={width},{height}", "about:blank"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        try:
            self.port = int(self._wait(os.path.join(folder, "DevToolsActivePort")).split()[0])
            page = next(t for t in self._json("/json/list") if t["type"] == "page")
            self.number, self.events = 0, []
            self.line = socket.create_connection(("127.0.0.1", self.port), 30)
            self.line.sendall((f"GET {page['webSocketDebuggerUrl'].split(str(self.port), 1)[1]} HTTP/1.1\r\nHost: 127.0.0.1:{self.port}\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                               f"Sec-WebSocket-Key: {base64.b64encode(os.urandom(16)).decode()}\r\nSec-WebSocket-Version: 13\r\n\r\n").encode())
            self.file = self.line.makefile("rb")
            while self.file.readline().strip():
                pass
            for domain in ("Page", "Runtime", "Log"):
                self.call(domain + ".enable")
            self.look(width, height, dark)
        except BaseException:
            self.close()
            raise

    def _wait(self, path: str) -> str:
        for _ in range(600):
            try:
                with open(path, encoding="utf-8") as f:
                    text = f.read()
                if "\n" in text:
                    return text
            except OSError:
                pass
            if self.process.poll() is not None:
                break
            time.sleep(0.05)
        raise OSError("the browser did not start")

    def _json(self, path: str):
        c = http.client.HTTPConnection("127.0.0.1", self.port, timeout=30)
        try:
            c.request("GET", path)
            return json.loads(c.getresponse().read())
        finally:
            c.close()

    def call(self, method: str, **params) -> dict:
        self.number += 1
        d = json.dumps({"id": self.number, "method": method, "params": params}).encode()
        size = bytes([0x80 | len(d)]) if len(d) < 126 else b"\xfe" + struct.pack(">H", len(d)) if len(d) < 65536 else b"\xff" + struct.pack(">Q", len(d))
        self.line.sendall(b"\x81" + size + b"\0\0\0\0" + d)                        # (a mask of zeros leaves the text as it is)
        while True:
            o = json.loads(self._message())
            if o.get("id") == self.number:
                if "error" in o:
                    raise RuntimeError(f"{method}: {o['error']['message']}")
                return o["result"]
            if "method" in o:
                self.events.append(o)

    def _message(self) -> bytes:
        out = b""
        while True:
            head = self.file.read(2)
            if len(head) < 2:
                raise OSError("the browser has gone")
            n = head[1] & 127
            if n > 125:
                n = int.from_bytes(self.file.read(2 if n == 126 else 8), "big")
            d = self.file.read(n)
            if head[0] & 15 < 3:
                out += d
                if head[0] & 0x80:
                    return out

    def look(self, width: int, height: int, dark: bool):
        self.call("Emulation.setDeviceMetricsOverride", width=width, height=height, deviceScaleFactor=1, mobile=False)
        self.call("Emulation.setEmulatedMedia", features=[{"name": "prefers-color-scheme", "value": "dark" if dark else "light"}])

    def js(self, code: str):
        r = self.call("Runtime.evaluate", expression=code, awaitPromise=True, returnByValue=True, userGesture=True)
        if "exceptionDetails" in r:
            raise RuntimeError(r["exceptionDetails"].get("exception", {}).get("description") or r["exceptionDetails"]["text"])
        return r["result"].get("value")

    def until(self, code: str, seconds: float = 60):
        end = time.monotonic() + seconds
        while True:
            got = self.js(f"(v => v instanceof Node || v)({code})")
            if got:
                return got
            if time.monotonic() > end:
                raise AssertionError(f"never true: {code}\n{self.js('location.hash')} {self.js('[...document.querySelectorAll(`input`)].map(e => e.value)')}\n{self.text('dialog') or self.text('.detail')}"[:3000])
            time.sleep(0.05)

    def open(self, address: str):
        self.call("Page.navigate", url=address)

    def click(self, words: str, where: str = "button, a, summary, label", within: str = "document"):
        """Clicks what is shown with these words, at its place on the screen, as a user does."""
        at = self.until(f"""(() => {{ const e = [...{within}.querySelectorAll({json.dumps(where)})].find(e => e.checkVisibility() && e.textContent.trim().startsWith({json.dumps(words)}));
            if (!e) return null; e.scrollIntoView({{ block: "nearest" }}); const r = e.getBoundingClientRect(); return [r.x + Math.min(r.width / 2, 60), r.y + r.height / 2]; }})()""")
        for kind in ("mousePressed", "mouseReleased"):
            self.call("Input.dispatchMouseEvent", type=kind, x=at[0], y=at[1], button="left", clickCount=1)

    def write(self, place: str, words: str):
        """Puts words into a field, in place of what is there."""
        self.until(f"(() => {{ const e = document.querySelector({json.dumps(place)}); if (!e) return false; e.focus(); if (e.select) e.select(); return true; }})()")
        self.call("Input.insertText", text=words)

    def press(self, key: str, code: int, text: str = ""):
        self.call("Input.dispatchKeyEvent", type="keyDown", key=key, windowsVirtualKeyCode=code, **({"text": text} if text else {}))
        self.call("Input.dispatchKeyEvent", type="keyUp", key=key, windowsVirtualKeyCode=code)

    def text(self, place: str = "body") -> str:
        return self.js(f"document.querySelector({json.dumps(place)})?.innerText || ''")

    def picture(self, path: str):
        d = base64.b64decode(self.call("Page.captureScreenshot", format="png")["data"])
        with open(path, "wb") as f:
            f.write(d)

    def faults(self) -> list:
        """Errors that the page or the browser wrote down."""
        self.js("0")
        out = [e["params"]["exceptionDetails"].get("exception", {}).get("description", "?") for e in self.events if e["method"] == "Runtime.exceptionThrown"]
        out += [str(e["params"]["args"]) for e in self.events if e["method"] == "Runtime.consoleAPICalled" and e["params"]["type"] == "error"]
        return out + [f"{e['params']['entry']['text']} {e['params']['entry'].get('url', '')}" for e in self.events if e["method"] == "Log.entryAdded" and e["params"]["entry"]["level"] == "error"]

    def close(self):
        if hasattr(self, "line"):
            try:
                self.call("Browser.close")
            except (OSError, RuntimeError):
                pass
            self.line.close()
        try:
            self.process.wait(10)
        except subprocess.TimeoutExpired:
            self.process.kill()
            self.process.wait()


class Browsed(data.Case):
    """A made-up world, its server, and a browser that shows it."""
    @classmethod
    def setUpClass(cls):
        super().setUpClass()
        cls.web = server.Server(cls.app, 0)
        cls.web.daemon_threads = False                                               # its end waits for all answers: one may still run a program in the made-up folder
        threading.Thread(target=cls.web.serve_forever, kwargs={"poll_interval": 0.05}, daemon=True).start()
        cls.folder = tempfile.TemporaryDirectory(ignore_cleanup_errors=True)
        cls.browser = Browser(cls.folder.name)
        cls.browser.open(cls.web.address)
        cls.browser.until("document.querySelectorAll('.row').length > 0")

    @classmethod
    def tearDownClass(cls):
        cls.browser.close()
        cls.web.shutdown()
        cls.web.server_close()
        time.sleep(0.3)
        cls.folder.cleanup()
        super().tearDownClass()

    refused = 0                                                                      # so many answers with "not possible" belong to a test

    def tearDown(self):
        faults = self.browser.faults()
        self.browser.events.clear()
        said = [bool(re.search(r"status of 4\d\d", f)) for f in faults]
        self.assertEqual((said.count(True), [f for f, no in zip(faults, said) if not no]), (self.refused, []), faults)

    def go(self, fragment):
        self.browser.js("document.querySelectorAll('dialog').forEach(d => d.close())")
        self.browser.js(f"location.hash = {json.dumps(fragment)}")

    def names(self):
        return self.browser.js("[...document.querySelectorAll('.row .name')].map(e => e.textContent)")


@unittest.skipUnless(EXE, "no Edge or Chrome is installed")
class Page(Browsed):
    def test_the_key_leaves_the_address(self):
        self.assertNotIn("key=", self.browser.js("location.href"))

    def test_search(self):
        b = self.browser
        self.go("#area=effects")
        b.write("input[type=search]", "class:sorcerer")
        b.until("document.querySelectorAll('.row').length === 2")
        self.assertEqual(self.names(), ["cine_blast", "si_storm"])
        self.assertIn("q=class%3Asorcerer", b.js("location.hash"))
        b.click("Cinematic only", "button.chip")
        b.until("document.querySelector('input[type=search]').value === 'class:sorcerer only:cinematic'")
        b.until("document.querySelector('.count').textContent.startsWith('Nothing fits')")
        b.click("Cinematic only", "button.chip")
        b.until("document.querySelectorAll('.row').length === 2")
        self.refused = 1
        b.write("input[type=search]", "status:nonsense")
        self.assertTrue(b.until("document.querySelector('.count .bad')?.textContent"))

    def test_a_filter_from_the_list(self):
        b = self.browser
        self.go("#area=effects&q=")
        b.js("(() => { const s = document.querySelector('.pick select'); s.value = 'class'; s.dispatchEvent(new Event('change')); })()")
        b.click("Sorcerer", ".choices button")
        b.until("document.querySelector('input[type=search]').value === 'class:sorcerer' && document.querySelectorAll('.row').length === 2")

    def test_an_effect_and_its_tabs(self):
        b = self.browser
        self.go("#area=effects&q=si_storm")
        b.click("si_storm", ".row .name")
        b.until("document.querySelector('.detail .path')?.textContent.includes('si_storm.fxspec')")
        for tab, words in (("Parts", "conditions"), ("Files it needs", "lost.prt"), ("Who names it", "abl.sith_inquisitor.storm"), ("Fields", "_fxemitterlist"), ("Compiled", "swfx 2")):
            b.click(tab, ".tabs button")
            b.until(f"document.querySelector('.detail .tab').innerText.toLowerCase().includes({json.dumps(words)})")
        self.assertIn("tab=compiled", b.js("location.hash"))

    STATE = "[...document.querySelectorAll('*')].find(e => e.view)?.view.state"

    @contextlib.contextmanager
    def made_up_runs(self):
        s = self.app.scenes
        real = s._files

        def files(key):
            first, made, total = real(key)
            made["materials"]["m"] = ["0" * 16, "SRCALPHA", "INVSRCALPHA"]
            return first, made, total
        with mock.patch.object(s, "_files", files), scenes.with_tool(self.app.config, __file__), mock.patch.object(s, "_draw", scenes.lines), \
             mock.patch.object(s, "picture", lambda k: scene.Raw(PIXEL, "image/png")):
            yield
            self.go("#area=status")
            self.browser.until("!document.querySelector('canvas')")

    def test_the_view(self):
        b = self.browser
        with self.made_up_runs():
            self.go(f"#area=effects&effect={data.key(data.STORM)}&tab=view")
            b.until(f"{self.STATE}?.loaded === 1 && {self.STATE}.counts[0].quads === 2")
            self.assertEqual(b.js(self.STATE)["counts"][0], {"sprites": 1, "arcs": 1, "ribbons": 0, "models": 0, "lights": 1, "projectors": 0, "quads": 2})
            self.assertAlmostEqual(b.js(self.STATE)["whole"], 4, 3)
            b.click("Pause")
            at = b.js(self.STATE)["t"]
            b.click("\u203a", ".player button")
            b.until(f"{self.STATE}.t > {at}")
            lit = "(() => { const c = document.querySelector('.stage canvas'), d = document.createElement('canvas'); d.width = c.width; d.height = c.height; const g = d.getContext('2d'); g.drawImage(c, 0, 0); return g.getImageData(0, 0, c.width, c.height).data.reduce((n, v, i) => n + (i % 4 < 3 && v > 240), 0); })()"
            b.until(f"{self.STATE}.waiting === 0")
            seen = b.js(lit)
            self.assertGreater(seen, 100)                                    # the made-up picture is white
            for words in ("sky", "lamp", "roar", "target's tail"):
                self.assertIn(words, b.text(".player"))
            b.click("Not", ".player .steps button")                          # without the first part, the one that draws
            b.until(f"{self.STATE}.counts[0].quads === 0")
            self.assertLess(b.js(lit), seen / 10)
            b.click("Show all of them")
            b.until(f"{self.STATE}.counts[0].quads === 2")
            self.assertTrue(b.js("document.querySelector('.badge').hidden"))
            b.click("The stage", "summary")
            b.js("(() => { const e = document.querySelector('.settings input[type=text]'); e.value = 'vfx_hand_left:vfx_chest:3'; e.dispatchEvent(new Event('change')); })()")
            b.until("document.querySelector('.badge')?.checkVisibility() && document.querySelector('.badge').textContent.includes('not from the effect')")

    def test_a_comparison(self):
        b = self.browser
        with self.made_up_runs():
            self.go(f"#area=effects&effect={data.key(data.STORM)}")
            b.js("sessionStorage.clear()")
            b.click("Compare", ".actions button")
            b.until(f"{self.STATE}?.loaded === 1")
            b.write(".compare input[type=search]", "blast")
            b.click("/art", ".compare li button")
            b.until(f"{self.STATE}?.loaded === 2 && document.querySelectorAll('.stage canvas').length === 2")
            b.click("\u00d7", ".compare figcaption button")
            b.until(f"{self.STATE}?.loaded === 1 && document.querySelectorAll('.stage canvas').length === 1")

    def test_an_ability_in_motion(self):
        b = self.browser
        with self.made_up_runs():
            self.go(f"#ability={data.ABILITY}&tab=view")
            b.until(f"{self.STATE}?.loaded > 0 && {self.STATE}.counts[0].quads > 0")
            self.assertEqual(b.js(self.STATE)["errors"], [])

    def test_an_ability(self):
        b = self.browser
        self.go(f"#ability={data.ABILITY}&distance=2")
        for tab, words in (("What is shown when", "0.4 s"), ("Rules", "cooldown"), ("Effects of the record", "part 1"), ("Draft a power", "still open")):
            b.click(tab, ".tabs button")
            b.until(f"document.querySelector('.detail').innerText.toLowerCase().includes({json.dumps(words)})")

    def test_choose_collect_and_save(self):
        b = self.browser
        self.go("#area=effects&q=class:sorcerer")
        b.until("document.querySelectorAll('.row').length === 2")
        for n in (0, 1):
            b.js(f"document.querySelectorAll('.row input')[{n}].click()")
        b.click("Add to a collection", ".chosen button")
        b.write("dialog input[type=text]", "Two Of Mine")
        b.click("Add", "dialog button.main")
        b.until("!document.querySelector('dialog')")
        self.assertEqual([(c["name"], c["items"]) for c in self.app.library.collections()], [("two_of_mine", 2)])
        self.go("#area=collections&collection=two_of_mine")
        self.refused = 1
        b.write(".items tbody tr:nth-child(1) td:nth-child(3) input", "blast one")
        b.press("Tab", 9)
        self.assertIn("a short name has", b.until("document.querySelector('.toast.bad')?.innerText"))      # and no blanks
        self.go("#area=status")
        self.go("#area=collections&collection=two_of_mine")
        b.click("Take out", ".items button")
        b.until("document.querySelectorAll('.items tbody tr').length === 1")
        self.assertEqual(len(self.app.library.read("two_of_mine")["items"]), 1)
        b.click("Save this view", "header button")
        b.write("dialog input[type=text]", "My look")
        b.click("Save", "dialog button.main")
        b.until("!document.querySelector('dialog')")
        self.assertEqual([v["address"] for v in self.app.library.views()], ["#area=collections&collection=two_of_mine"])

    def test_many_effects_are_asked_about(self):
        b = self.browser
        self.go(f"#ability={data.ABILITY}")
        with mock.patch.object(export, "MANY", 1), mock.patch.dict(self.app.config.values, assets="logs"):
            b.click("Make a package of its 2 effects", "button")
            self.assertNotIn("although", b.until("document.querySelector('dialog')?.innerText"))
            b.click("Make it", "dialog button.main")
            b.until("document.querySelector('dialog').innerText.includes('although')")
        b.click("Cancel", "dialog button")
        b.until("!document.querySelector('dialog')")
        self.refused = 1

    def test_a_package_of_what_a_search_finds(self):
        """From both lists; what is left out and that it ran is said at the end."""
        b, asked = self.browser, []

        def run(config, cat, request, job):
            asked.append((request["name"], [p for p, *_ in request["effects"]]))
            return {"file": "library/exports/x/x.pk3", "size": 5000, "missing": [], "notes": [], "left_out": request["left_out"], "checked": True,
                    "counts": {"effects": 2, "with": 0, "materials": 1, "models": 0, "sounds": 0, "files": 7, "ran": 2}}
        with mock.patch.object(server.export, "run", run), mock.patch.dict(self.app.config.values, assets="logs"):
            for area, said in (("effects", "2 effects ran without an error"), ("abilities", "never_there.fxspec: abl.sith_inquisitor.storm names it")):
                self.go(f"#area={area}")
                b.until("document.querySelectorAll('.row').length > 2 && document.querySelector('.side .bar button').hidden")          # not of everything there is
                self.go(f"#area={area}&q=class:sorcerer")
                b.click("Make a package", ".side .bar button")
                b.click("Make it", "dialog button.main")
                b.until(f"document.querySelector('dialog')?.innerText.includes({json.dumps(said)})")
                b.click("Good", "dialog button")
        self.assertEqual(asked, [("sorcerer", [data.BLAST, data.STORM])] * 2)

    def test_what_is_there_is_not_written_over(self):
        b, lib = self.browser, self.app.library
        lib.write({"name": "my_set", "title": "My set", "items": [{"effect": data.key(p), "alias": a} for p, a in ((data.STORM, "one"), (data.DUST, "two"))]})
        lib.write_view({"name": "old_look", "address": "#area=status"})
        self.go("#area=collections")
        b.click("From a class or a search", "button")
        b.write("dialog input[placeholder]", "dust")
        b.write("dialog input:not([placeholder])", "My set")
        b.click("Make it", "dialog button.main")
        self.assertIn("already", b.until("document.querySelector('dialog .bad-text').textContent"))
        self.go("#area=collections")
        b.click("Save this view", "header button")
        b.write("dialog input[type=text]", "Old look")
        b.click("Save", "dialog button.main")
        self.assertIn("already", b.until("document.querySelector('dialog .bad-text').textContent"))
        self.go("#area=collections")
        self.refused = 2
        self.assertEqual(([i["alias"] for i in lib.read("my_set")["items"]], [v["address"] for v in lib.views() if v["name"] == "old_look"]), (["one", "two"], ["#area=status"]))
        lib.remove("my_set")
        lib.remove_view("old_look")

    def test_changes_one_after_the_other(self):
        """Quick changes are all kept, and what is being written in the next field stays there."""
        b, lib = self.browser, self.app.library
        lib.write({"name": "quick", "items": [{"effect": data.key(p)} for p in (data.STORM, data.DUST, data.LOOP, data.ALONE)]})
        self.go("#area=collections&collection=quick")
        b.until("document.querySelectorAll('.items tbody tr').length === 4")
        write, done = lib.write, []

        def saved(n):
            end = time.monotonic() + 30
            while len(done) < n and time.monotonic() < end:
                time.sleep(0.05)
            self.assertEqual(len(done), n)

        def slow(body):
            time.sleep(0.3)
            got = write(body)
            done.append(len(got["items"]))
            return got
        with mock.patch.object(lib, "write", slow):
            b.write(".items tbody tr:nth-child(1) td:nth-child(3) input", "storm")
            b.write(".items tbody tr:nth-child(2) td:nth-child(3) input", "dust")
            b.write(".items tbody tr:nth-child(2) td:nth-child(4) input", "a note")
            b.write(".items tbody tr:nth-child(3) td:nth-child(4) input", "not left yet")
            b.until("document.querySelector('.items tbody tr:nth-child(3) td:nth-child(4) input').value === 'not left yet'")
            saved(3)
            time.sleep(0.3)                                                          # (the page has the answer of the last one now)
            self.assertEqual(b.js("document.activeElement.value"), "not left yet")
            self.assertEqual([(i["alias"], i["note"]) for i in lib.read("quick")["items"]], [("storm", ""), ("dust", "a note"), ("", ""), ("", "")])
            b.press("Tab", 9)
            b.js("[...document.querySelectorAll('.items button')].slice(2).forEach(e => e.click())")                                  # two at once
            b.until("document.querySelectorAll('.items tbody tr').length === 2")
            saved(6)
        self.assertEqual([i["alias"] for i in lib.read("quick")["items"]], ["storm", "dust"])
        lib.remove("quick")

    def test_nothing_runs_over_the_edge(self):
        b = self.browser
        try:
            for size in ((1920, 1080), (1280, 720), (1024, 700)):
                b.look(*size, dark=size[0] != 1280)
                for f in (f"#effect={data.key(data.STORM)}", f"#effect={data.key(data.STORM)}&tab=files", f"#ability={data.ABILITY}", "#area=collections", "#area=status"):
                    self.go(f)
                    b.until("document.querySelector('main').innerText.length > 80 && !document.querySelector('.wait')")
                    self.assertEqual(b.js("""[...document.querySelectorAll("header, main, .side, .detail")].filter(e => e.scrollWidth > e.clientWidth + 1).map(e => `${e.className || e.tagName} ${e.scrollWidth} > ${e.clientWidth}`)"""), [], (size, f))
        finally:
            b.look(1280, 720, True)


BAD = '<img src=x onerror="window.hurt=1"><script>window.hurt=1</script>'


@unittest.skipUnless(EXE, "no Edge or Chrome is installed")
class Words(Browsed):
    """A world in which every name that the game could give has tags in it. None of them may become an element, a script or an address."""

    @classmethod
    def setUpClass(cls):
        text = BAD.replace("<", "&lt;").replace(">", "&gt;")
        storm = data.effect(text, _fxEmitterList=[data.item(text, "storm_parent.prt", _fxAttachBone=text, _fxCheckDynData="true", extra=f"<f name='_fxStartIF'><k>{text}</k><e>{text}</e></f>")],
                            _fx3DSoundList=[data.item(text, "Play_" + text)], _fxModelList=[data.item(text, text)])
        files = {data.STORM: storm, data.HIDDEN: data.effect(text, _fxEmitterList=[data.item("e", "bit.prt")]), data.PARENT: data.particle("BASIC_EMITTER", EmitSpec=data.SUB, Name=BAD)}
        records, lines = data.abilities(), data.lines()
        for r in records.values():
            r.update(name=BAD, description=BAD, build=BAD)
            r["fields"].update({BAD: BAD, "ablTargetRule": BAD})
        cast = records[data.ABILITY]
        cast["effects"][0]["sub"][0]["Conditions"] = [[BAD, {BAD: BAD}]]
        stage = cast["appearances"][0]["stages"]
        stage[0]["do"][1]["params"]["DynamicData"] = [BAD, BAD]
        stage[0]["do"][0]["anim"]["timing"][0]["clip"] = BAD
        stage[1]["do"][0]["params"]["ProjectileName"], stage[2]["when"], stage[8]["when"] = BAD, [f"projectile '{BAD}' hits"], [BAD]
        for o in lines:
            if o["t"] == "abl":
                o["name"] = BAD
            elif o["t"] == "pack" and o["npc"]:
                o["npc"] = [["npc." + BAD, BAD]]
        with mock.patch.dict(data.FILES, files), mock.patch.object(data, "abilities", lambda: records), mock.patch.object(data, "lines", lambda: lines):
            super().setUpClass()

    @classmethod
    def change(cls):
        w = cls.world.work
        for name, was in (("maps/projects/tomb.json", "Old Tomb"), ("styles.json", "Sorcerer"), ("styles.json", "Lightning"), ("users.tsv", "ex.talk"), ("users.tsv", "ex.crate"), ("logs/draw1_0.tsv.problems", "nonsense")):
            t = (w / name).read_text(encoding="utf-8")
            assert was in t, name
            (w / name).write_text(t.replace(was, BAD if name[-4:] != "json" else json.dumps(BAD)[1:-1]), encoding="utf-8")
        (w / "maps/projects/tomb/extract/effects.json").write_text(json.dumps([{"path": data.DUST}]), encoding="utf-8")       # an effect without a path is listed by the name in it

    def test_words_of_the_game_are_only_text(self):
        b = self.browser
        # with a map's title in it, what a collection holds, and each tab
        self.app.library.write({"name": "tags", "title": BAD, "note": BAD, "items": [{"effect": data.key(data.STORM), "note": BAD}, {"ability": data.ABILITY}]})
        tabs = lambda what, *names: [f"#{what}&tab={t}" for t in names]
        views = ["#area=effects&q=img", "#area=abilities&q=img", *tabs(f"effect={data.key(data.STORM)}", "overview", "parts", "files", "callers", "fields", "compiled"), *tabs(f"effect={data.key(data.PARENT)}", "overview", "fields"),
                 *tabs(f"effect={data.key(data.DUST)}", "overview", "callers"), *tabs(f"effect={data.key(data.BLAST)}", "overview", "callers"), *tabs(f"ability={data.ABILITY}", "timeline", "rules", "record", "draft"),
                 *tabs(f"ability={data.SAME}", "rules"), "#area=collections&collection=tags"]
        for f in views:
            place = ".detail .tab" if "tab=" in f else ".detail" if "collection=" in f else ".rows"
            b.js(f"document.querySelector({json.dumps(place)})?.replaceChildren()")          # (what is there after this is of the new view)
            self.go(f)
            b.until(f"document.querySelector({json.dumps(place)})?.innerText.includes('<img src=x')")
            time.sleep(0.1)
            self.assertEqual(b.js("[window.hurt === undefined, document.querySelectorAll('main img, main script, dialog img, #toasts img').length]"), [True, 0], f)
        b.js("(() => { const s = document.querySelector('#areas a[data-area=effects]'); s.click(); })()")
        for kind in ("class", "map", "bone", "scene", "sound", "condition"):
            b.js(f"(() => {{ const s = document.querySelector('.pick select'); s.value = {json.dumps(kind)}; s.dispatchEvent(new Event('change')); }})()")
            b.until("document.querySelector('.choices').innerText.includes('<img src=x')")
            self.assertEqual(b.js("[window.hurt === undefined, document.querySelectorAll('main img, main script').length]"), [True, 0], kind)
        # and if one ever did, the page may not run it
        b.js("document.getElementById('main').insertAdjacentHTML('beforeend', '<img src=\"icon.svg\" onload=\"window.hurt=1\">')")
        time.sleep(0.3)
        self.assertTrue(b.js("window.hurt === undefined"))
        self.assertTrue(all("Content Security Policy" in f for f in b.faults()), b.faults())                # (the browser says that it refused)
        b.events.clear()


if __name__ == "__main__":
    unittest.main()
