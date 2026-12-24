"""One effect explained: warnings, parts, fields, and the tree of its files."""
import os
import unittest
from unittest import mock

import test_workspace_data as data
from test_workspace_data import ALONE, BIT, BLAST, BROKEN, DUST, GONE, LOOP, LOOSE, PARENT, PRT, SPARK, STORM, STRIKE, SUB
from swtorfx.workspace import Refused


class Effect(data.Case):
    def tell(self, path):
        return self.app.effects.describe(data.key(path))

    def tree(self, path):
        return self.app.effects.tree(data.key(path))["rows"]

    def test_what_it_is(self):
        o = self.tell(STORM)
        self.assertEqual((o["path"], o["build"], o["other_name"], o["size"], o["archive"]), (STORM, data.BUILD, False, len(data.FILES[STORM]), "made.tor"))
        self.assertEqual([(n["kind"], n["name"]) for n in o["nodes"]], [("master", "M"), ("emitter", "sky"), ("light", "lamp"), ("sound3d", "roar")])
        sky = o["nodes"][1]
        self.assertEqual((sky["bone"], sky["attach"], sky["start"], sky["resource"], sky["why"]), ("vfx_aim01", "CASTER", {"event": "ONFXSTART", "delay": 0.0, "by": [0]}, "storm_parent.prt", ""))
        self.assertEqual(o["conditions"], [{"n": 1, "name": "TRAILS", "value": "TRUE", "off": False, "sets": ""}])
        self.assertTrue(self.tell(BLAST)["other_name"])
        self.assertEqual(self.tell(BIT)["settings"], [["Name", "made_up"], ["ParticleType", "BILLBOARD_POINT"], ["TextureName", "\\art\\fx\\texture\\spark.tga"]])

    def test_what_is_wrong(self):
        codes = lambda p: [(w["code"], w["value"]) for w in self.tell(p)["warnings"] if w["level"] != "info"]
        self.assertEqual(sorted(codes(STRIKE)), [("missing-file", PRT + "lost.prt"), ("missing-file", GONE)])
        self.assertEqual(codes(ALONE), [("not-played", "no sound event to play")])    # that it draws nothing is no fault of a sound
        (nothing, value), = codes(LOOP)
        self.assertEqual(nothing, "drew-nothing")
        self.assertRegex(value, r"in the run of \d+ \w+ \d{4} ")                 # a result of a run has its day
        self.assertEqual({c for c, _ in codes(DUST)}, {"over-a-limit", "value-not-read", "bad-time"})
        broken = self.tell(BROKEN)
        self.assertEqual((broken["warnings"][0]["code"], broken["warnings"][0]["level"], broken["nodes"]), ("damaged", "error", []))

    def test_who_is_not_there(self):
        for f in (self.app.effects.describe, self.app.effects.tree, lambda k: self.app.catalog.callers(k, 5)):
            with self.assertRaises(Refused) as e:
                f("0" * 16)
            self.assertEqual(e.exception.status, 404)

    def test_tree(self):
        got = [(r["depth"], r["state"], r["kind"], r["path"] or r["original"], r["times"]) for r in self.tree(STORM)]
        self.assertEqual(sorted(got), sorted([
            (0, "found", "effect", STORM, 0), (1, "event", "sound", "Play_made_up_roar", 1), (1, "engine", "engine", "/engine/light.lit", 1), (1, "rule", "particle", PARENT, 1), (2, "found", "particle", SUB, 1),
            (3, "rule", "effect", STRIKE, 1), (4, "rule", "particle", BIT, 2), (5, "found", "texture", SPARK, 1), (4, "missing", "particle", PRT + "lost.prt", 1), (4, "missing", "texture", GONE, 1)]))
        rows = self.tree(STORM)
        self.assertEqual([r["n"] for r in rows], list(range(len(rows))))
        self.assertTrue(all(r["up"] is None or rows[r["up"]]["depth"] == r["depth"] - 1 and r["up"] < r["n"] for r in rows))
        lost = next(r for r in rows if r["path"].endswith("lost.prt"))
        self.assertEqual(lost["chain"], [STORM, PARENT, SUB, STRIKE, PRT + "lost.prt"])

    def test_a_loop_ends(self):
        rows = self.tree(LOOP)
        self.assertEqual([(r["state"], r["path"].rpartition("/")[2], r.get("see")) for r in rows], [("found", "loop.fxspec", None), ("rule", "back.prt", None), ("loop", "loop.fxspec", 0)])

    def test_the_same_file_by_two_ways_stands_once(self):
        two = data.effect("two", _fxEmitterList=[data.item("a", "bit.prt"), data.item("b", PRT + "bit.prt")])
        with unittest.mock.patch.object(type(self.app.effects), "reader", lambda s: (lambda k: two if k == data.key(BLAST) else data.FILES[BIT] if k == data.key(BIT) else None, data.tempfile.TemporaryDirectory())):
            rows = self.tree(BLAST)
        self.assertEqual([(r["state"], r["path"], r.get("see")) for r in rows], [("found", BLAST, None), ("rule", BIT, None), ("found", SPARK, None), ("again", BIT, 1)])

    def test_damaged_and_odd_files(self):
        self.assertEqual([(r["state"], r["path"]) for r in self.tree(BROKEN)], [("damaged", BROKEN)])
        self.assertEqual([r["state"] for r in self.tree(ALONE)], ["found", "unsupported"])
        self.assertIn("_FxSpec", self.app.effects.raw(data.key(BROKEN), False)["text"])
        with self.assertRaises(Refused) as e:
            self.app.effects.compiled(data.key(BROKEN))
        self.assertEqual(e.exception.status, 422)

    def test_a_loose_effect(self):
        o = self.tell(LOOSE)
        self.assertEqual((o["archive"], o["other_name"], len(o["nodes"])), ("loose", True, 2))
        self.assertEqual([r["state"] for r in self.tree(LOOSE)], ["found", "rule", "found"])

    def test_fields(self):
        r = self.app.effects.raw(data.key(STORM), False)["rows"]
        self.assertIn([0, "displayName", "si_storm"], r)
        at = r.index([0, "_fxEmitterList", ""])
        self.assertEqual((r[at + 1], r[at + 2]), ([1, "[0] sky", ""], [2, "_fxName", "sky"]))
        self.assertEqual(self.app.effects.raw(data.key(STORM), True)["text"].encode(), data.FILES[STORM])
        self.assertIn([0, "ParticleType", "BILLBOARD_POINT"], self.app.effects.raw(data.key(BIT), False)["rows"])
        self.assertTrue(self.app.effects.compiled(data.key(STORM))["text"].startswith("swfx "))

    def test_a_run_older_than_the_tool(self):
        value = lambda: next(w["value"] for w in self.app.effects.describe(data.key(LOOP))["warnings"] if w["code"] == "drew-nothing")
        self.assertNotIn("built again", value())
        tool = self.world.work / "swfx_tool.exe"
        tool.write_bytes(b"x")
        os.utime(tool, (4e9, 4e9))
        with mock.patch.dict(self.app.config.values, tool="swfx_tool.exe"):
            self.assertIn("built again", value())
            self.assertTrue(self.app.catalog.status()["run_old"])


if __name__ == "__main__":
    unittest.main()
