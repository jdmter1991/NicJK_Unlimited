"""Motion selection and timing checks without proprietary game files."""
import sys
import unittest
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from rots_core.forge_plans import plans


class Timings(unittest.TestCase):
    def setUp(self):
        self.slot = dict(name="BOTH_A2_T__B_", ms=199, fingerprint="a",
                         flow=[dict(ms=n) for n in (239, 199, 806)], picks=[])
        self.source = dict(path="move.bnm", actor="donor", frames=121, seconds=2,
                           clip="move", paired=False, sha256="test")
        self.pick = dict(kind="full", slot=self.slot["name"], fingerprint="a", jaMs=199,
                         note="", target="rots_humanoid_anakin", first=0, last=120, source="move",
                         mode="raw", adjust=1, rate=1, durationMs=2000, path="move.bnm", sha256="test")
        self.second = dict(self.pick, kind="stock", target="rots_humanoid_obiwan")

    def build(self):
        keys = [self.pick, self.second]
        data = dict(version=1, stage="proposals", picks={p["target"]+"/"+p["slot"]:p for p in keys})
        return plans(data, ["rots_humanoid_anakin", "rots_humanoid_obiwan"], [self.slot], [self.source])

    def active(self):
        return self.build()["rots_humanoid_anakin"]["choices"][0]

    def test_longer(self):
        self.assertEqual(self.active()["duration_ms"], 2000)
        self.assertEqual(self.active()["last"], 120)
        self.assertEqual(self.build()["rots_humanoid_obiwan"]["choices"][0]["kind"], "stock")

    def test_slow(self):
        self.pick.update(adjust=.5, rate=.5, durationMs=4000)
        self.assertEqual(self.active()["duration_ms"], 4000)

    def test_match_only_when_requested(self):
        for name, duration in (("ja", 199), ("flow", 1244)):
            self.pick.update(mode=name, adjust=1.25, rate=2000/duration*1.25, durationMs=duration/1.25)
            self.assertAlmostEqual(self.active()["duration_ms"], duration/1.25)

    def test_reject(self):
        for key, value in [("target","../elsewhere"), ("sha256","different"), ("last",25),
                           ("adjust",0), ("rate",float("nan")), ("durationMs",199), ("fingerprint","b")]:
            with self.subTest(key=key):
                original = self.pick[key]
                self.pick[key] = value
                with self.assertRaises(ValueError):
                    self.build()
                self.pick[key] = original

    def test_optional_excerpt(self):
        self.slot["picks"].append(dict(id="take", sha="p", path="move.bnm", source="move", first=5, last=21))
        self.pick.update(kind="fitted", first=5, last=21, id="take", packedSha256="p", durationMs=199)
        self.assertEqual(self.active()["timing"], "excerpt")
        self.pick.update(first=0)
        with self.assertRaises(ValueError):
            self.build()
