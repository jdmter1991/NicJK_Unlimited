"""The package tool's command line: names, and the bone that stands in for the target's ground point."""
import glob
import os
import re
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
from swtorfx import pack  # noqa: E402


class FakeArchives:
    def __init__(self, path):
        pass

    def read(self, path):
        return None

    def build(self):
        return "test"


class Command(unittest.TestCase):
    def run_it(self, *args):
        def add(self, path, alias="", data=None):
            self.effects[path] = {"key": "00"}
            if alias:
                self.aliases[alias] = path
        with tempfile.TemporaryDirectory() as d, mock.patch.object(pack.tor, "Archives", FakeArchives), mock.patch.object(pack.Pack, "add", add), mock.patch("builtins.print"):
            code = pack.main(["game", os.path.join(d, "out"), "t", *args])
            cfg = os.path.join(d, "out", "ext_data", "swtorfx.cfg")
            if not os.path.exists(cfg):
                return code, None
            with open(cfg, encoding="ascii") as f:
                return code, f.read()

    def test_names(self):
        self.assertEqual(self.run_it("b=art/fx/b", "a=art/fx/a"), (0, 'a "art/fx/a"\nb "art/fx/b"\n'))

    def test_ground(self):
        for order in (("ground:a=vfx_aim01", "a=art/fx/a", "b=art/fx/b"), ("a=art/fx/a", "b=art/fx/b", "ground:a=vfx_aim01")):
            self.assertEqual(self.run_it(*order), (0, 'a "art/fx/a" target_ground=vfx_aim01\nb "art/fx/b"\n'))

    def test_ground_is_refused(self):
        for bad in ("ground:a=", "ground:a", 'ground:a=x"y', "ground:a=two words", "ground:a=" + "x" * 32, "ground:nobody=vfx_aim01"):
            with self.assertRaises(SystemExit, msg=bad):
                self.run_it("a=art/fx/a", bad)

    def test_a_list(self):
        with tempfile.TemporaryDirectory() as d:
            p = os.path.join(d, "list.txt")
            with open(p, "w", encoding="utf-8") as f:
                f.write("# names\na=art/fx/a   # one\n\nground:a=vfx_aim01\n")
            self.assertEqual(self.run_it("@" + p, "b=art/fx/b"), (0, 'a "art/fx/a" target_ground=vfx_aim01\nb "art/fx/b"\n'))

    def test_icons_alone_leave_the_names_of_other_packages(self):
        with mock.patch.object(pack.Pack, "icon", lambda self, name, icon: None):
            self.assertEqual(self.run_it("icon:swtor_shock=shock"), (0, None))

    def test_sounds(self):
        """The event's files, and once the effect that plays it."""
        got = []

        class Sounds:
            def event(self, name):
                got.append(name)
                return ([[0.0] * 480], False, 0) if name != "Play_gone" else None
        with mock.patch.object(pack.sound, "of_game", lambda arch, studio: Sounds()), mock.patch.object(pack.sound, "wav", lambda a: b"w"):
            self.assertEqual(self.run_it("--studio", "x", "sound:Play_a", "sound:Play_gone", "sound:Play_a", "sound:Stop_b", "sound:Play_x y", "a=art/fx/a")[0], 0)
            self.assertEqual(got, ["Play_a", "Play_gone"])
            with mock.patch.object(pack.Pack, "add") as add:
                p = pack.Pack(lambda path: None, "t", sounds=Sounds())
                p.power_sound("Play_a")
                p.power_sound("Play_gone")
            self.assertEqual([c.args for c in add.call_args_list], [(pack.SPEAKER,)] * 2)
        self.assertEqual({n.rsplit(".")[-1] for n in p.files}, {"snd", "wav"})
        self.assertEqual([p.files[f"swtorfx/{pack.sound.file_key('Play_gone')}.snd"], len(p.files)], [b"loop 0\n", 3])
        self.assertTrue(any("Play_gone" in n for n in p.notes))
        self.assertEqual(self.run_it("sound:Play_a"), (0, None))          # without the Studio: silent, and no table of names

    def test_every_sound_of_the_powers_is_in_the_list(self):
        root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
        events = set()
        for f in glob.glob(os.path.join(root, "assets", "japro", "ext_data", "forceabilities", "*.ability")):
            with open(f, encoding="utf-8") as t:
                text = t.read()
            events.update(re.findall(r'^\tsound\s+\w+ "(\w+)"', text, re.M))
            events.update(re.findall(r'"@audio" "(\w+)', text))
        words = pack.words(os.path.join(root, "tools", "swtorfx", "power_sounds.txt"))
        self.assertGreater(len(events), 25)
        self.assertEqual(sorted(words), sorted("sound:" + e for e in events))

    def test_every_power_has_an_icon(self):
        root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
        powers = set()
        for f in glob.glob(os.path.join(root, "assets", "japro", "ext_data", "forceabilities", "*.ability")):
            with open(f, encoding="utf-8") as t:
                powers.update(re.findall(r"^ability[ \t]+(\w+)", t.read(), re.M))
        icons = [w[5:].partition("=")[0] for w in pack.words(os.path.join(root, "tools", "swtorfx", "power_icons.txt"))]
        self.assertTrue(powers)
        self.assertEqual(sorted(icons), sorted(powers))


if __name__ == "__main__":
    unittest.main()
