"""The view's server side: what may be asked, what is given to swfx_tool, and what comes back. The tool itself is not run here."""
import gzip
import json
import os
import sys
import unittest
from unittest import mock

import test_workspace_data as data
from test_workspace_data import BIT, BROKEN, SPARK, STORM, STRIKE
from swtorfx.workspace import Refused, scene

NODES = [[0, "master", "M"], [1, "emitter", "sky"], [2, "light", "lamp"], [3, "sound3d", "roar"]]


def lines(command):
    """What the tool says, for an effect with one sprite that rises, one arc and a lamp."""
    o = dict(a.split("=", 1) for a in command[3:])
    n = int(float(o["seconds"]) / float(o["step"]) + .5)
    white = [1, 1, 1, 1]
    out = [{"scene": 1, "step": float(o["step"]), "nodes": NODES}]
    for i in range(n):
        out.append({"sprites": [["m", 0, 0, 1, 1, [0, .1 + i / n / 10, .3], [1, 0, 0], [0, 1, 0], [0, 1, 0], .1, .1, 0, 0, 0, white, 0, 0, 0, 1]],
                    "strips": [["m", 0, 1, [[0, .1, 0, .02, 0, *white], [0, .1, 1, .02, 1, *white]], 1]], "ribbons": [], "meshes": [], "lamps": [[0, .1, .5, .3, 1, .5, .2, 2]], "shines": []})
    out.append({"end": 1, "done": 1, "dropped": 0, "most": 2, "sounds": [[0, 3, "Play_made_up_roar"]], "trace": [[0, 1, "start"], [1, 1, "stop"], [0, 2, "start"]], "asked": ["caster+vfx_aim01", "target-tail"], "problems": []})
    return [json.dumps(x).encode() for x in out], ""


def with_tool(config, tool):
    real = type(config).need
    return mock.patch.object(type(config), "need", lambda c, name: tool if name == "tool" else real(c, name))


class Scene(data.Case):
    def setUp(self):
        self.tool = self.world.work / "tool.exe"
        self.tool.write_bytes(b"not run")
        self.need = with_tool(self.app.config, str(self.tool))
        self.need.start()
        self.addCleanup(self.need.stop)

    def run_it(self, path, **q):
        given = []
        with mock.patch.object(self.app.scenes, "_draw", side_effect=lambda c: (given.append(c), lines(c))[1]):
            r = self.app.scenes.run(data.key(path), scene.Request.of(q))
        got = [json.loads(x) for x in gzip.decompress(r.data).split(b"\n")]
        return got, given

    def test_what_may_be_asked(self):
        good = scene.Request.of({"seconds": "2.5", "stop": "1", "pose": "left", "sides": "tc", "carry": "vfx_hand_left:vfx_chest:3.5", "params": "SIZE=2\n@RANGE=1 2 3", "seed": "7"})
        self.assertEqual((good.seconds, good.stop, good.pose, good.sides, good.seed, good.params), (2.5, 1, "left", "tc", 7, (("SIZE", "2"), ("@RANGE", "1 2 3"))))
        words = good.words()
        self.assertIn("carry=vfx_hand_left:vfx_chest:3.5", words)
        self.assertEqual(words[-2:], ["SIZE=2", "@RANGE=1 2 3"])
        for bad in ({"seconds": "0"}, {"seconds": "61"}, {"seconds": "nan"}, {"distance": "1e3"}, {"distance": "-1"}, {"seed": "1.5"}, {"pose": "../x"}, {"sides": "c"}, {"carry": "a:b"}, {"carry": "a:b:0"},
                    {"carry": "a b:c:1"}, {"params": "files=C:/"}, {"params": "small=1"}, {"params": "X"}, {"params": "X=\u0416"}, {"params": "\n".join(f"P{i}=1" for i in range(33))}):
            with self.assertRaises(Refused, msg=bad):
                scene.Request.of(bad)

    def test_no_parameter_is_an_option_of_the_tool(self):
        options = {w.split("=")[0] for w in scene.Request().words()}
        self.assertTrue(all(o == o.lower() for o in options))                   # and parameters have capital letters only

    def test_the_poses(self):
        self.assertEqual(scene.figure("stand"), scene.BODY)
        self.assertNotEqual(scene.figure("left")["vfx_hand_left"], scene.BODY["vfx_hand_left"])
        self.assertEqual(scene.figure("left")["vfx_hand_right"], scene.BODY["vfx_hand_right"])
        self.assertTrue(set(scene.LIKE.values()) <= set(scene.BODY))
        for name, (x, y, z) in scene.BODY.items():
            if name.endswith("_left") and name.replace("_left", "_right") in scene.BODY:
                self.assertEqual(scene.BODY[name.replace("_left", "_right")], (-x, y, z), name)

    def test_a_run(self):
        got, (command,) = self.run_it(STORM)
        head, end = got[0], got[-1]
        self.assertEqual((command[1], os.path.basename(command[2]), command[4]), ("draw", data.key(STORM) + ".swfx", "all=3"))
        folder = os.path.dirname(command[2])
        self.assertTrue({data.key(p) + e for p, e in ((STORM, ".swfx"), (STRIKE, ".swfx"), (BIT, ".prt"))} <= set(os.listdir(folder)))
        self.assertEqual((head["nodes"], head["key"], head["figure"]["pelvis"], len(got), end["end"]), (NODES, data.key(STORM), [0, .1, 0], 122, 1))
        self.assertTrue(any("lost.prt" in n for n in head["notes"]))
        images = {m[0] for m in head["materials"].values()}
        self.assertIn(SPARK, {self.app.scenes._known("pictures", i)["texture"] for i in images})
        self.assertIn(SPARK, head["textures"].values())
        again, given = self.run_it(STORM)
        self.assertEqual((again, given), (got, []))                             # kept
        self.assertEqual(len(self.run_it(STORM, seed="2")[1]), 1)               # another question
        self.tool.write_bytes(b"another build")
        self.assertEqual(len(self.run_it(STORM)[1]), 1)                         # another tool

    def test_a_particle_alone(self):
        got, (command,) = self.run_it(BIT)
        with open(command[2], "rb") as f:
            text = f.read()
        self.assertIn(b'f _fxResourceName "' + BIT.encode() + b'"', text)
        self.assertEqual(got[-1]["end"], 1)

    def test_what_cannot_be_shown(self):
        for path, status in ((BROKEN, 422), ("/not/there.fxspec", 404)):
            with self.assertRaises(Refused) as e:
                self.run_it(path)
            self.assertEqual(e.exception.status, status)

    def test_only_what_a_run_has_named(self):
        for f in (self.app.scenes.picture, self.app.scenes.model):
            with self.assertRaises(Refused) as e:
                f("0" * 16)
            self.assertEqual(e.exception.status, 404)

    def test_the_tool(self):
        """With a small program in its place: numbers that JSON does not have, half a line, an old one, too much, a failure."""
        def told(code):
            file = self.world.work / "made.py"
            file.write_text("import sys\n" + code, encoding="utf-8")
            return self.app.scenes._draw([sys.executable, str(file)])
        got, cut = told("print('{\"scene\":1}'); print('{\"a\":[nan,-inf,1.5,-nan(ind)]}'); sys.stdout.write('{\"half')")
        self.assertEqual((got, cut), ([b'{"scene":1}', b'{"a":[0,0,1.5,0]}'], ""))
        for code, status in (("print('{\"step\":1}')", 503), ("sys.exit('no such thing')", 500), ("pass", 500)):
            with self.assertRaises(Refused) as e:
                told(code)
            self.assertEqual(e.exception.status, status)
        with mock.patch.object(scene, "MOST", 1000):
            got, cut = told("print('{\"scene\":1}')\nwhile True: print('{\"x\":\"' + 'y' * 90 + '\"}')")
        self.assertTrue(cut and len(got) < 12)

    def test_old_runs_go(self):
        self.run_it(STORM, seed="11")
        with mock.patch.object(scene, "KEEP", 0):
            self.app.scenes._tidy()
        self.assertEqual(os.listdir(self.app.scenes._file("runs")), [])


if __name__ == "__main__":
    unittest.main()
