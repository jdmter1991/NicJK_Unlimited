"""Run with python -m unittest discover -s tools/assets."""
from hashlib import sha256
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
from zipfile import ZipFile, ZipInfo

import assemble as a


class ContentPack(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.output = self.root / "japro-assets.pk3"
        self.addon = self.root / "optional-assets.pk3"
        self.key = "models/players/_humanoid/_humanoid.gla"
        self.rig = "models/players/rots_humanoid_test/animation.cfg"
        self.inputs = [
            self.pk3("core.pk3", (self.key, b"core"), ("cfg/readme", b"test")),
            self.pk3(a.BANK, (self.key, b"casts"), ("items/a.swfx", b"visual"), ("sound/a.wav", b"audio")),
            self.pk3(a.MOTIONS, (self.rig, b"jump")),
        ]
        hashes = tuple(sha256(b).hexdigest() for b in (b"core", b"casts"))
        override = patch.object(a, "OVERRIDES", {self.key: hashes})
        override.start()
        self.addCleanup(override.stop)

    def pk3(self, name, *entries):
        p = self.root / name
        with ZipFile(p, "w") as archive:
            for k, v in entries:
                archive.writestr(k, v)
        return p

    def test_override_and_repeatable_digest(self):
        one = a.assemble(*self.inputs, self.output, self.addon)
        with ZipFile(self.output) as z:
            self.assertEqual(set(z.namelist()), {self.key, "cfg/readme"})
            self.assertEqual(z.read(self.key), b"core")
        with ZipFile(self.addon) as z:
            self.assertEqual(len(z.namelist()), 4)
            self.assertEqual(z.read(self.key), b"casts")
            self.assertEqual(z.read(self.rig), b"jump")
            self.assertEqual(z.read("sound/a.wav"), b"audio")
            self.assertEqual(z.read("items/a.swfx"), b"visual")
        self.assertEqual(one, a.assemble(*self.inputs, self.output, self.addon))

    def test_same_checksums_for_windows_and_unix_checkouts(self):
        # The engine uses the ordered list of entry CRCs for pure servers.
        with ZipFile(self.inputs[2], "a") as z:
            z.writestr("models/players/rots_humanoid_test/hips.cfg", b"pack\nonly\n")
        with ZipFile(self.inputs[1], "a") as z:
            z.writestr("ext_data/swtorfx.cfg", b"effects\n")
        builds = []
        for newline in (b"\n", b"\r\n"):
            main = self.pk3("platform.pk3", (self.key, b"core"),
                            ("ext_data/p.ABILITY", newline.join((b"one", b"two", b""))),
                            ("ui/a.menu", b"first\r\nsecond\nthird"),
                            ("sound/test.wav", b"\x00\n\xff"), ("data.bin", b"line\n"),
                            ("data.skin", b"\x00binary\n"))
            builds.append(a.assemble(main, *self.inputs[1:], self.output, self.addon))
            with ZipFile(self.output) as z:
                self.assertEqual(z.read("ext_data/p.ABILITY"), b"one\r\ntwo\r\n")
                self.assertEqual(z.read("ui/a.menu"), b"first\r\nsecond\r\nthird")
                self.assertEqual(z.read("sound/test.wav"), b"\x00\n\xff")
                self.assertEqual(z.read("data.bin"), b"line\n")
                self.assertEqual(z.read("data.skin"), b"\x00binary\n")
            with ZipFile(self.addon) as z:
                self.assertEqual(z.read("models/players/rots_humanoid_test/hips.cfg"), b"pack\nonly\n")
                self.assertEqual(z.read("ext_data/swtorfx.cfg"), b"effects\n")
        self.assertEqual(*builds)

    def test_no_traversal_or_nested_packages(self):
        for name in ("", "b//c", "/test", "..", "a/../b", "b/./c", "a\\b", "x:y", "b.PK3", "z.Zip"):
            with self.subTest(name=name), self.assertRaises(ValueError):
                a.key(name)

    def test_collision_does_not_replace_good_file(self):
        self.output.write_bytes(b"old")
        with ZipFile(self.inputs[1], "a") as z:
            z.writestr("CFG/README", b"collision")
        with self.assertRaises(ValueError):
            a.assemble(*self.inputs, self.output, self.addon)
        self.assertEqual(self.output.read_bytes(), b"old")

    def test_distinct_outputs(self):
        with self.assertRaises(ValueError):
            a.assemble(*self.inputs, self.output, self.output)

    def test_rollback_on_locked_addon(self):
        self.output.write_bytes(b"old")
        self.addon.mkdir()
        with self.assertRaises(OSError):
            a.assemble(*self.inputs, self.output, self.addon)
        self.assertEqual(self.output.read_bytes(), b"old")

    def test_bad_cast_or_base(self):
        for index in (0, 1):
            with self.subTest(index=index):
                saved = self.inputs[index].read_bytes()
                self.pk3(self.inputs[index].name, (self.key, b"incompatible"))
                with self.assertRaises(ValueError):
                    a.assemble(*self.inputs, self.output, self.addon)
                self.inputs[index].write_bytes(saved)

    def test_unknown_humanoid_payload(self):
        with ZipFile(self.inputs[2], "a") as z:
            z.writestr("scripts/ignored.cfg", b"extra")
        with self.assertRaises(ValueError):
            a.assemble(*self.inputs, self.output, self.addon)

    def test_symlink(self):
        with ZipFile(self.inputs[0], "a") as z:
            link = ZipInfo("link")
            link.external_attr = 0o120777 << 16
            z.writestr(link, b"target")
        with self.assertRaises(ValueError):
            a.assemble(*self.inputs, self.output, self.addon)

    def test_check_pins_before_output(self):
        p = self.inputs[1]
        spec = {"bytes": p.stat().st_size, "sha256": a.digest(p)}
        self.assertEqual(a.package(self.root, "fixture", a.BANK, spec, False), p)
        with self.assertRaises(ValueError):
            a.package(self.root, "fixture", a.BANK, dict(spec, sha256="0" * 64), True)
        with self.assertRaises(FileNotFoundError):
            a.package(self.root / "missing", "fixture", a.BANK, spec, False)
        with self.assertRaises(ValueError):
            a.assemble(*self.inputs, self.inputs[0], self.addon)


if __name__ == "__main__":
    unittest.main()
