"""The package tool's command line: names, and the bone that stands in for the target's ground point."""
import os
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
        def add(self, path, alias, data=None):
            self.effects[path] = {"key": "00"}
            self.aliases[alias] = path
        with tempfile.TemporaryDirectory() as d, mock.patch.object(pack.tor, "Archives", FakeArchives), mock.patch.object(pack.Pack, "add", add), mock.patch("builtins.print"):
            code = pack.main(["game", os.path.join(d, "out"), "t", *args])
            with open(os.path.join(d, "out", "ext_data", "swtorfx.cfg"), encoding="ascii") as f:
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


if __name__ == "__main__":
    unittest.main()
