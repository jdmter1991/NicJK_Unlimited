"""Packages: what goes in, the check that opens them again, and that a broken one is found."""
import hashlib
import io
import json
import os
import pathlib
import re
import socket
import subprocess
import sys
import unittest
import zipfile
from unittest import mock

import numpy as np
from PIL import Image

import test_workspace_data as data
from swtorfx import pack
from swtorfx.workspace import Refused, config, export, jobs


def picture() -> bytes:
    out = io.BytesIO()
    Image.fromarray(np.full((8, 8, 4), 200, np.uint8), "RGBA").save(out, "PNG")
    return out.getvalue()


def read(path):
    return picture() if path == data.SPARK else data.FILES.get(path)


class Export(unittest.TestCase):
    def setUp(self):
        self.world = data.World()
        self.addCleanup(self.world.close)
        (self.world.work / "assets").mkdir()
        self.app = self.world.app()
        self.addCleanup(self.app.close)
        self.app.config.values["assets"] = "assets"
        self.out = self.world.work / "out"
        self.out.mkdir()
        self.enterContext(mock.patch("builtins.print"))

    def plan(self, *items, **more):
        return export.plan(self.app.config, self.app.catalog, self.app.library, {"name": "mine", "items": list(items), **more})

    def make(self, *items, tool="", **more):
        r = {**self.plan(*items, **more), "out": str(self.out), "room": str(self.world.work), "tool": tool, "index_build": data.BUILD, "commit": "c"}
        return export.make(r, read, data.BUILD)

    def names(self):
        with zipfile.ZipFile(self.out / "mine.pk3") as z:
            return {n: z.read(n) for n in z.namelist()}

    def test_what_is_asked_for(self):
        storm, blast = data.key(data.STORM), data.key(data.BLAST)
        p = self.plan({"effect": storm, "alias": "storm"}, {"effect": storm}, {"ability": data.ABILITY})
        self.assertEqual(p["effects"], [[data.STORM, "storm", ""], [data.BLAST, "", ""]])
        self.assertEqual(self.plan({"abilities": "class:sorcerer"})["effects"], [[data.BLAST, "", ""], [data.STORM, "", ""]])
        self.assertEqual(self.plan({"effect": storm, "alias": "storm"}, aliases=False)["effects"], [[data.STORM, "", ""]])
        loose = self.plan({"effect": data.key(data.LOOSE)})["effects"][0]
        self.assertEqual((loose[0], os.path.basename(loose[2])), (data.LOOSE, "my_loose.fxspec"))
        p = self.plan({"ability": data.ABILITY})
        self.assertEqual(p["left_out"], [{"key": "", "path": data.FX + "test/never_there.fxspec", "why": "abl.sith_inquisitor.storm names it, the archives do not have it"}])
        self.assertEqual(p["sums"], {data.key(x): hashlib.sha256(data.FILES[x]).hexdigest() for x in (data.STORM, data.STRIKE, data.BLAST)})
        for body, code in (({"name": "../x", "items": [{"effect": blast}]}, "bad-name"), ({"name": "x", "items": []}, "bad-item"), ({"name": "x", "items": [{"ability": data.LOST}]}, "nothing"), ({"name": "x"}, "bad-item")):
            with self.assertRaises(Refused) as e:
                export.plan(self.app.config, self.app.catalog, self.app.library, body)
            self.assertEqual(e.exception.code, code)
        with mock.patch.object(export, "MANY", 1), self.assertRaises(Refused) as e:
            self.plan({"ability": data.ABILITY})
        self.assertEqual((e.exception.status, e.exception.code), (409, "many"))
        with mock.patch.object(export, "MANY", 1):
            self.assertEqual(len(self.plan({"ability": data.ABILITY}, many=True)["effects"]), 2)

    def test_each_file_once_and_a_true_manifest(self):
        m = self.make({"effect": data.key(data.STORM), "alias": "storm"}, {"effect": data.key(data.BLAST)}, {"effect": data.key(data.DUST)})
        files = self.names()
        self.assertEqual((m["counts"]["effects"], m["counts"]["with"], m["counts"]["files"], m["checked"]), (3, 1, len(files), True))
        self.assertEqual(sum(n.endswith(".png") for n in files), 1)                  # four effects, one picture
        self.assertEqual({n: hashlib.sha256(d).hexdigest() for n, d in files.items()}, {n: f["sha256"] for n, f in m["files"].items()})
        self.assertEqual(m["package"]["sha256"], hashlib.sha256((self.out / "mine.pk3").read_bytes()).hexdigest())
        self.assertEqual(json.loads((self.out / "mine.manifest.json").read_text(encoding="utf-8")), m)
        self.assertEqual(sorted(m["missing"]), sorted(["missing " + " > ".join([data.STORM, data.PARENT, data.SUB, data.STRIKE, data.PRT + "lost.prt"]), f"{data.STRIKE}/arc: missing {data.GONE}"]))
        self.assertEqual(files["ext_data/swtorfx.cfg"].decode(), f'storm "{data.STORM}"\n')
        self.assertIn(f"swtorfx/{data.key(data.STRIKE)}.swfx", files)
        self.assertNotIn(str(self.world.work), json.dumps(m))

    def test_another_game_than_the_catalogue_knows(self):
        r = {**self.plan({"effect": data.key(data.STORM)}), "out": str(self.out), "room": str(self.world.work), "tool": "", "index_build": data.BUILD, "commit": ""}
        self.assertEqual([n for n in export.make(r, read, data.BUILD)["notes"] if "catalogue" in n], [])
        changed = data.effect("si_strike", _fxEmitterList=[data.item("one", "bit.prt")])
        m = export.make(r, lambda p: changed if p == data.STRIKE else read(p), "b2")
        self.assertEqual([n for n in m["notes"] if "catalogue" in n], [f"the installed game (build b2) is not the one of the catalogue (build {data.BUILD}): what is packed is what is installed",
                                                                     f"{data.STRIKE}: the catalogue knows another version of this file than the one that is packed"])

    def test_which_code_made_it(self):
        m = self.make({"effect": data.key(data.BLAST)}, tool=sys.executable)
        self.assertRegex(m["code"] + m["tool"], r"^[0-9a-f]{128}$")
        with open(sys.executable, "rb") as f:
            self.assertEqual(m["tool"], hashlib.sha256(f.read()).hexdigest())
        a, b = self.world.work / "a.py", self.world.work / "b.py"
        a.write_bytes(b"x\n"), b.write_bytes(b"y\n")
        one = export.code_sum([str(a), str(b)])
        a.write_bytes(b"x\r\n")
        self.assertEqual(export.code_sum([str(a), str(b)]), one)                      # a checkout with other line ends is the same code
        a.write_bytes(b"z\n")
        self.assertNotEqual(export.code_sum([str(a), str(b)]), one)

    def test_the_game_reads_as_many_short_names(self):
        with open(os.path.join(config.REPOSITORY, "codemp", "cgame", "cg_swtorfx.c"), encoding="utf-8", errors="replace") as f:
            game = f.read()
        names, text = (int(re.search(p, game)[1]) for p in (r"swfxAlias\[(\d+)\]", r"static char\s+text\[(\d+)\]"))
        self.assertLessEqual((export.ALIASES, export.ALIAS_FILE + 1), (names, text))

    def test_sounds_that_cannot_be_read_are_said(self):
        said = lambda **more: [n for n in self.make({"effect": data.key(data.STORM)}, **more)["notes"] if "sounds" in n]
        self.assertEqual([len(said()), "Durasteel" in said()[0], said(sounds=False)], [1, True, ["without sounds: they were not asked for"]])

    def test_without_short_names_it_does_not_hide_those_of_others(self):
        self.make({"effect": data.key(data.BLAST)})
        self.assertNotIn("ext_data/swtorfx.cfg", self.names())

    def test_a_loose_and_a_damaged_effect(self):
        m = self.make({"effect": data.key(data.LOOSE)}, {"effect": data.key(data.BROKEN)})
        self.assertEqual(m["effects"][data.LOOSE]["sha256"], hashlib.sha256((self.world.work / "loose/my_loose.fxspec").read_bytes()).hexdigest())
        self.assertTrue(any(data.BROKEN in n for n in m["notes"]))
        with self.assertRaises(Refused):
            self.make({"effect": data.key(data.BROKEN)})

    def test_a_package_that_is_not_whole_is_found(self):
        self.make({"effect": data.key(data.STORM), "alias": "storm"})
        good = self.names()
        self.assertEqual(export.check(good, "mine"), [])
        png = next(n for n in good if n.endswith(".png"))
        for change, said in (({png: None}, "which is not there"), ({png: b"\x89PNG broken"}, "no whole picture"), ({"swtorfx/mine.json": None}, "is missing"), ({f"swtorfx/{data.key(data.STRIKE)}.swfx": None}, "which is not there"),
                             ({"swtorfx/extra.prt": b"x"}, "is not in the list"), ({"../evil.cfg": b"x"}, "does not belong"), ({"ext_data/other.cfg": b"x"}, "does not belong"), ({"swtorfx/s/a.wav": b"no"}, "is no WAV"),
                             ({"swtorfx/a.snd": b"loop 0\nfile swtorfx/s/none.wav 1.0\n"}, "swtorfx/s/none.wav, which is not there"), ({"ext_data/swtorfx.cfg": b'x "/art/fx/fxspec/none.fxspec"\n'}, "which is not there")):
            files = {n: d for n, d in {**good, **change}.items() if d is not None}
            self.assertTrue(any(said in w for w in export.check(files, "mine")), (change.keys(), export.check(files, "mine")))

    def test_a_file_lost_while_writing_is_found(self):
        whole = pack.write

        def loses(out, files):
            whole(out, {n: d for n, d in files.items() if not (out.endswith(".pk3") and n.endswith(".prt"))})
        with mock.patch.object(export.pack, "write", loses), self.assertRaises(Refused) as e:
            self.make({"effect": data.key(data.BLAST)})
        self.assertIn("differs", str(e.exception))

    def test_what_nothing_can_draw_is_said(self):
        with mock.patch.object(export, "drawn", lambda tool, folder, key, s: ({"swtorfx/m/0123456789abcdef"}, [])):
            m = self.make({"effect": data.key(data.BLAST)}, tool=sys.executable)
        self.assertEqual((m["counts"]["ran"], m["missing"]), (1, [f"nothing to draw it with: swtorfx/m/0123456789abcdef (in {data.BLAST})"]))

    def test_a_tool_that_fails_does_not_stop_the_package(self):
        two = {"effect": data.key(data.BLAST)}, {"effect": data.key(data.DUST)}
        broken = self.world.work / "broken.exe"
        broken.write_bytes(b"this is no program")
        m = self.make(*two, tool=str(broken))
        self.assertEqual((m["counts"]["ran"], m["checked"], sum("were not tried: swfx_tool does not start" in n for n in m["notes"])), (0, True, 1))
        with mock.patch.object(export, "drawn", lambda tool, folder, key, s: (set(), ["bad file"] if key == data.key(data.BLAST) else [])):
            m = self.make(*two, tool=sys.executable)
        self.assertEqual((m["counts"]["effects"], m["counts"]["ran"], f"{data.BLAST}: bad file" in m["notes"]), (2, 1, True))

    def test_what_the_tool_says(self):
        """A made-up tool: what it draws is read from its lines; its errors and a run that does not end are said."""
        frame = {"sprites": [["aa", 1]], "strips": [], "ribbons": [["", 1]], "meshes": [["bb", 1]], "shines": [{"layers": [{"image": "cc"}, {"image": ""}]}]}
        tool = self.world.work / "tool.cmd"

        def says(code):
            (self.world.work / "say.py").write_text(code, encoding="utf-8")
            tool.write_text(f'@"{sys.executable}" "%~dp0say.py" %*\n', encoding="utf-8")
            return export.drawn(str(tool), str(self.out), "ff", 120)
        self.assertEqual(says(f"print('hello'); print({json.dumps(json.dumps(frame))})"), ({"swtorfx/m/aa", "swtorfx/bb.swmdl", "swtorfx/t/cc.png", "swtorfx/g/cc.grid"}, []))
        self.assertEqual(says("import sys; sys.stderr.write('bad file\\n' * 20000); sys.exit(3)"), (set(), ["bad file"]))
        self.assertEqual(says("import sys; sys.exit(3)"), (set(), ["the test run ended with 3"]))

    @unittest.skipUnless(os.environ.get("SWFX_TOOL"), "SWFX_TOOL is not set")
    def test_the_real_tool_finds_everything(self):
        m = self.make({"effect": data.key(data.BLAST)}, tool=os.environ["SWFX_TOOL"])
        self.assertEqual((m["counts"]["ran"], m["missing"]), (1, []))

    def export(self, job=None, **more):
        """The whole way with the packer in this process instead of one of its own."""
        def run(job, args, cwd, env, seconds, line):
            with open(args[-1], encoding="utf-8") as f:
                r = json.load(f)
            line("PART 0.5 packing")
            export.make(r, read, data.BUILD)
            return 0
        with mock.patch.object(jobs.Job, "run", run):
            return export.run(self.app.config, self.app.catalog, self.plan({"effect": data.key(data.BLAST)}, **more), job or jobs.Job(1, "x", None))

    def test_into_the_library(self):
        cache = self.world.work / "cache/workspace"
        (cache / "export_left").mkdir()                                              # by a workspace that was ended hard
        (cache / "export_left" / "request.json").write_text("{}")
        job = jobs.Job(1, "x", None)
        for turn in range(3):
            got = self.export(job)
        self.assertEqual(list(cache.glob("export*")), [])
        self.assertEqual((got["file"], got["checked"], job.part), ("library/exports/mine/mine.pk3", True, 0.99))
        exports = self.world.work / "library/exports"
        self.assertEqual(sorted(p.name for p in exports.iterdir()), ["mine", "mine.old"])
        self.assertEqual(sorted(p.name for p in (exports / "mine").iterdir()), ["mine.manifest.json", "mine.pk3"])
        self.assertEqual([(x["name"], x["effects"], x["missing"]) for x in export.kept(self.app.config)], [("mine", 1, 0)])

    def test_a_package_that_cannot_be_replaced_stays(self):
        first = self.export()["sha256"]
        exports = self.world.work / "library/exports"
        there = lambda: (sorted(p.name for p in exports.iterdir()), hashlib.sha256((exports / "mine/mine.pk3").read_bytes()).hexdigest())
        replace = os.replace

        def fails(a, b):
            if os.path.basename(a) == "done":
                raise PermissionError(13, "in use")
            replace(a, b)
        with mock.patch.object(export.os, "replace", fails), self.assertRaises(Refused) as e:
            self.export()
        self.assertEqual((e.exception.code, there()), ("in-use", (["mine"], first)))
        self.assertIn("take another name", str(e.exception))
        self.assertEqual(list((self.world.work / "cache/workspace").glob("export*")), [])
        if os.name == "nt":                                                          # before the work, not after it
            with open(exports / "mine/mine.pk3", "rb"), mock.patch.object(export, "pack_in", side_effect=AssertionError), self.assertRaises(Refused) as e:
                self.export()
            self.assertEqual((e.exception.code, there()), ("in-use", (["mine"], first)))
        with self.assertRaises(Refused) as e:
            self.export(name="nul")
        self.assertEqual(e.exception.code, "bad-name")

    def test_a_packer_that_fails(self):
        def run(job, args, cwd, env, seconds, line):
            line("Traceback: C:/private/path")
            line("REFUSED the package is not whole")
            return 1
        with mock.patch.object(jobs.Job, "run", run), self.assertRaises(Refused) as e:
            export.run(self.app.config, self.app.catalog, self.plan({"effect": data.key(data.BLAST)}), jobs.Job(1, "x", None))
        self.assertEqual(str(e.exception), "the package is not whole")
        self.assertFalse(any((self.world.work / "library/exports").iterdir()))


class Programs(unittest.TestCase):
    """What only shows with other programs around it."""
    env = {**os.environ, "PYTHONPATH": str(pathlib.Path(export.__file__).resolve().parents[2]), "PYTHONDONTWRITEBYTECODE": "1"}

    def python(self, code, *args, **kw):
        p = subprocess.Popen([sys.executable, "-c", code, *args], stdin=subprocess.PIPE, stdout=subprocess.PIPE, env=self.env, text=True, **kw)
        self.addCleanup(lambda: (p.kill(), p.wait(), p.stdin.close(), p.stdout.close()))
        return p

    def test_the_commit_beside_a_thread_that_reads_the_input(self):
        """As --with-parent has it: git must not wait for that input as well."""
        p = self.python("import sys, threading, time\nfrom swtorfx.workspace import export\nthreading.Thread(target=lambda: sys.stdin.buffer.read(1), daemon=True).start()\ntime.sleep(0.3)\n"
                        "t = time.time()\nc = export.commit()\nprint(time.time() - t, repr(c), flush=True)\nimport os; os._exit(0)")
        seconds, commit = p.stdout.readline().split()
        self.assertLess(float(seconds), 45)
        self.assertEqual(eval(commit), export.commit())

    def test_the_packer_ends_with_a_server_that_is_ended_hard(self):
        """The packer holds a connection to this test, which ends when it ends."""
        with socket.create_server(("127.0.0.1", 0)) as here:
            here.settimeout(120)
            packer = f"import socket, time\nfrom swtorfx.workspace import export\nexport.end_with_parent()\ns = socket.create_connection(('127.0.0.1', {here.getsockname()[1]}))\ntime.sleep(600)"
            p = self.python("import sys\nfrom swtorfx.workspace import jobs\njobs.Job(1, 'x', None).run([sys.executable, '-c', sys.argv[1]], '.')", packer)
            line, _ = here.accept()
            with line:
                line.settimeout(1)
                with self.assertRaises(socket.timeout):
                    line.recv(1)                                                     # it works as long as the server does
                p.kill()
                line.settimeout(120)
                try:
                    self.assertEqual(line.recv(1), b"")
                except ConnectionResetError:
                    pass


if __name__ == "__main__":
    unittest.main()
