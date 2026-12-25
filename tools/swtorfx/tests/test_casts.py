"""Animations, skeletons, Vorbis and the builder, on files made here. python -m unittest swtorfx.tests.test_casts"""
import os
import struct
import tempfile
import unittest
import zipfile
from unittest import mock

import numpy as np

from swtorfx import build, casts, jba, vorbis
from swtorfx.nodexml import FormatError

N = len(jba.BONES)


def clip(frames=9, fps=15.0, bones=N, at=lambda b, f: (0.0, 0.1, 0.0)):
    """One block; every bone has a base turn and keys for its place."""
    head = bytearray(0x60)
    struct.pack_into("<4sIQffI", head, 0, b"JAWB", 2, 0, (frames - 1) / fps, fps, 1)
    struct.pack_into("<I", head, 0x30, bones)
    head += b"\0" * (0x88 - len(head))
    step = 0.001
    table = b"".join(struct.pack("<12f", step * 1000, step * 1000, step * 1000, -500, -500, -500, 0, 0, 0, 0, 0, 0) for _ in range(bones))
    d = bytes(head) + table
    d += b"\0" * (jba._up(len(d)) - len(d))
    d += struct.pack("<4I", bones, 0, 0, 0) + struct.pack("<8I", 0, 0, 0, 0, frames, 0, 0, 0) * bones
    for b in range(bones):
        for f in range(frames):
            x, y, z = at(b, f)
            u = [int(round((v * 1000 + 500) / (step * 1000))) for v in (x, -z, y)]        # y and z are exchanged in the file
            d += struct.pack("<I", u[0] << 21 | u[1] << 10 | u[2])
    return d


class Animations(unittest.TestCase):
    def test_places_and_turns(self):
        c = jba.read(clip(at=lambda b, f: (0.0, 0.1, 0.01 * f)))
        self.assertEqual(c.turns.shape, (N, 9, 4))
        np.testing.assert_allclose(c.turns[3, 2], (0, 0, 0, 1), atol=1e-9)
        np.testing.assert_allclose(c.places[5, 4], (0, 0.1, 0.04), atol=1e-6)

    def test_damaged(self):
        good = clip()
        for bad in (b"", good[:40], good[:0x500], good[:-40], b"XXXX" + good[4:], good[:0x30] + b"\xff\xff\xff\x7f" + good[0x34:]):
            with self.assertRaises(FormatError):
                jba.read(bad)

    def test_tables(self):
        c = casts.clips()
        self.assertEqual(len({x.name for x in c}), len(c))
        self.assertTrue(all(x.hand in ("left", "right", "both", "none") for x in c))
        self.assertEqual([p.name for p in next(x for x in c if x.name == "cb_saber_ravage_whole").parts][0], "cb_saber_ravage_start_01")

    def test_quaternions(self):
        q = np.random.default_rng(1).normal(size=(200, 4))
        q /= np.linalg.norm(q, axis=1, keepdims=True)
        m = casts._turns(q)
        np.testing.assert_allclose(casts._turns(casts._quaternions(m)[:, [1, 2, 3, 0]]), m, atol=1e-9)


def gla(frames=4):
    links = [x.split()[0] for x in casts._lines("cast_bones.txt")]
    names = ["model_root"] + links
    parent = {x.split()[0]: x.split()[2] for x in casts._lines("cast_bones.txt")}
    skel, offs = b"", []
    for n in names:
        offs.append(53 * 4 + len(skel))
        p = -1 if n == "model_root" else 0 if parent[n] == "-" else names.index(parent[n])
        skel += n.encode().ljust(64, b"\0") + struct.pack("<Ii", 0, p) + struct.pack("<24f", *([0.0] * 24)) + struct.pack("<i", 0)
    at = 100 + 212 + len(skel)
    table = b"\0\0\0" * 53 * frames
    table += b"\0" * (-len(table) % 4)
    pool = struct.pack("<7H", 49149, 32766, 32766, 32766, 32768, 32768, 32768) + b"\0\0"
    head = struct.pack("<4si64sf6i", b"2LGA", 6, b"x", 1.0, frames, at, 53, at + len(table), 100, at + len(table) + len(pool))
    return head + struct.pack("<53i", *offs) + skel + table + pool


class Skeletons(unittest.TestCase):
    def test_frames_behind_the_old_ones(self):
        g = casts.Gla(gla())
        new = np.zeros((3, 53, 7), "<u2")
        new[1, 7] = 5
        d = g.with_frames(new)
        h = casts.Gla(d)
        self.assertEqual(h.frames, 7)
        self.assertEqual(d[100:g.at], g.d[100:g.at])
        self.assertEqual(d[h.at:h.at + 4 * 159], g.d[g.at:g.at + 4 * 159])
        o = h.at + (5 * 53 + 7) * 3
        i = int.from_bytes(d[o:o + 3], "little")
        self.assertEqual(struct.unpack_from("<7H", d, h.pool + 14 * i), (5,) * 7)

    def test_frames_in_the_place_of_old_ones(self):
        g = casts.Gla(gla())
        new, put = np.zeros((2, 53, 7), "<u2"), np.full((2, 53, 7), 9, "<u2")
        d = g.with_frames(new, [(1, put)])
        h = casts.Gla(d)
        self.assertEqual(h.frames, 6)
        got = [struct.unpack_from("<7H", d, h.pool + 14 * int.from_bytes(d[h.at + f * 159:h.at + f * 159 + 3], "little"))[0] for f in range(6)]
        self.assertEqual(got, [49149, 9, 9, 49149, 0, 0])
        with self.assertRaises(FormatError):
            g.with_frames(new, [(3, put)])

    def test_refused(self):
        for bad in (b"", b"2LGA" + b"\0" * 200, gla()[:-1]):
            with self.assertRaises(FormatError):
                casts.Gla(bad)


class Sounds(unittest.TestCase):
    def test_library(self):
        for i in (0, 100, 300, 500):
            b = vorbis.book(i)
            self.assertTrue(b.dims and b.longest)
        with self.assertRaises(FormatError):
            vorbis.book(5000)

    def test_a_code_is_read_back(self):
        b = vorbis.book(40)
        for bits, hit in enumerate(b.fast):
            if hit:
                r = vorbis.Bits(struct.pack("<Q", bits))
                self.assertEqual((b.read(r), r.at), hit)

    def test_damaged(self):
        head = struct.pack("<HHIIHH", 0xFFFF, 1, 44100, 0, 0, 0) + b"\0" * 0x32
        d = b"fmt " + struct.pack("<I", len(head)) + head + b"data" + struct.pack("<I", 8) + b"\0" * 8
        for bad in (b"", b"RIFF", b"RIFF" + struct.pack("<I", 4 + len(d)) + b"WAVE" + d):
            with self.assertRaises(FormatError):
                vorbis.decode(bad)


class Builder(unittest.TestCase):
    def test_projectile(self):
        like = "<n><f name='_fxAttachBone'></f><f>si_ball_lightning_projectile_core.prt</f></n><n><f name='_fxAttachBone'></f><f>si_ball_lightning_proj_trail.prt</f></n>"
        got = build.projectile(like.encode("utf-16-le")).decode("utf-16-le")
        self.assertEqual(got.count("'_fxAttachBone'>vfx_hand_right<"), 2)
        self.assertNotIn("si_ball", got)
        with self.assertRaises(ValueError):
            build.projectile("".encode())

    def test_name(self):
        with self.assertRaises(SystemExit):
            build.main(["nowhere", "package.part"])

    def test_sets(self):
        class Made:
            def __init__(self, *a):
                pass

            def onto(self, d, stances):
                return b"new" + d, b"cfg"
        with tempfile.TemporaryDirectory() as t, mock.patch.object(build.casts, "Casts", Made):
            a, b = os.path.join(t, "a.pk3"), os.path.join(t, "b.pk3")
            with zipfile.ZipFile(a, "w") as z:
                z.writestr("models/players/_humanoid_rots_x/_humanoid.gla", b"g")
                z.writestr("models/players/_humanoid_rots_x/animation.cfg", b"c")
            build.onto_sets(mock.Mock(), a, b)
            with zipfile.ZipFile(b) as z:
                self.assertEqual({n: z.read(n) for n in z.namelist()}, {"models/players/_humanoid_rots_x/_humanoid.gla": b"newg", "models/players/_humanoid_rots_x/animation.cfg": b"c",
                                                                        "models/players/_humanoid_rots_x/swtor_casts.cfg": b"cfg"})
            with self.assertRaises(SystemExit):
                build.onto_sets(mock.Mock(), b, os.path.join(t, "c.pk3"))
            with self.assertRaises(SystemExit):
                build.onto_sets(mock.Mock(), a, a)
            self.assertEqual(sorted(os.listdir(t)), ["a.pk3", "b.pk3"])


if __name__ == "__main__":
    unittest.main()
