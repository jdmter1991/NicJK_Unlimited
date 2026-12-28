"""Sound events: a made-up bank, whose sounds are sine tones of known pitch, and the core's reports. No game data."""
import os, pathlib, struct, sys, unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[2]))
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import numpy as np  # noqa: E402
from swtorfx import sound  # noqa: E402
from test_graph import effect, item  # noqa: E402
from test_particle import TOOL, Draw  # noqa: E402

F = lambda *v: struct.pack(f"<{len(v)}f", *v)


def props(**kw):
    ids = {"gain": 0, "cents": 2, "repeats": 6}
    p = sorted((ids[k], struct.pack("<I", v) if k == "repeats" else F(v)) for k, v in kw.items())
    return bytes([len(p)]) + bytes(k for k, _ in p) + b"".join(v for _, v in p)


def base(parent, spread=b"\0", **kw):
    return b"\0\0" + struct.pack("<II", 0, parent) + b"\0\0" + props(**kw) + spread


def tone(oid, parent, wid, **kw):
    return oid, sound.SOUND, struct.pack("<IIIIII", 0x40001, 0, wid, 0, 0, 0) + b"\0" + base(parent, **kw)


def box(oid, parent, kids, loops=1, ms=1000.0, fade=0, mode=0, on=0, order=None, **kw):
    order = order or kids
    return (oid, sound.RANDOM, base(parent, **kw) + struct.pack("<HfffHBBBBBBBB", loops, ms, 0, 0, 1, fade, 0, mode, 0, 1, 0, on, 1)
            + struct.pack(f"<I{len(kids)}I", len(kids), *kids) + struct.pack("<H", len(order)) + b"".join(struct.pack("<II", k, 50000) for k in order))


def layer(oid, parent, kids, **kw):
    return oid, sound.LAYER, base(parent, **kw)


def bank(objs, plays, tones):
    """plays: event name -> objects or (kind, object, {property: milliseconds}); tones: sound -> (Hz, seconds)"""
    h, n = b"", 0
    data, didx = b"", b""
    for wid, (hz, s) in tones.items():
        didx += struct.pack("<III", wid, len(data), 8)
        data += F(hz, s)
    for e, what in plays.items():
        acts = []
        for w in what:
            kind, target, p = w if isinstance(w, tuple) else (0x0403, w, {})
            n += 1
            acts.append(900000 + n)
            objs = objs + [(acts[-1], sound.ACTION, struct.pack("<HI", kind, target) + bytes([len(p)]) + bytes(p) + b"".join(struct.pack("<I", v) for v in p.values())
                            + b"\0\4" + struct.pack("<I", 7))]          # no random ranges, the curve of the fade, the bank
        objs = objs + [(sound.fnv(e), sound.EVENT, struct.pack(f"<I{len(acts)}I", len(acts), *acts))]
    for oid, kind, b in objs:
        h += struct.pack("<BII", kind, len(b) + 4, oid) + b
    out = b""
    for tag, d in ((b"BKHD", struct.pack("<II", 62, 1)), (b"DIDX", didx), (b"DATA", data), (b"HIRC", struct.pack("<I", len(objs)) + h)):
        out += tag + struct.pack("<I", len(d)) + d
    return out


def sounds(objs, plays, tones):
    d = bank(objs, plays, tones)

    def decode(b):
        hz, s = struct.unpack("<2f", b)
        return np.sin(np.arange(int(s * 44100)) * hz * 2 * np.pi / 44100)[:, None] * 0.5, 44100
    return sound.Sounds([(7, d)], lambda k: {7: d}[k], decode)


def pitch(a):
    return np.abs(np.fft.rfft(a * np.hanning(len(a)))).argmax() * sound.RATE / len(a)


class Mix(unittest.TestCase):
    def test_event_gain_is_case_insensitive_and_local(self):
        class Bank:
            def event(self, name):
                return [np.full(2205, 0.1)], False, 0.0

        def first(name):
            files, _ = sound.files(Bank(), name)
            return struct.unpack_from("<h", next(v for k, v in files.items() if k.endswith(".wav")), 44)[0]

        self.assertAlmostEqual(first("Play_ability_JediConsular_salvation_cast") / first("other"), 10 ** 0.5, places=2)

    def test_empty_mix_is_not_a_random_take(self):
        class Bank:
            def event(self, name):
                return [np.zeros(1), np.full(2205, 0.001)], False, 0.0

        files, note = sound.files(Bank(), "rumble")
        base = "swtorfx/s/" + sound.file_key("rumble")
        self.assertFalse(note)
        self.assertNotIn(base + "0.wav", files)
        self.assertIn(base + "1.wav", files)
        manifest = files["swtorfx/" + sound.file_key("rumble") + ".snd"]
        self.assertEqual(manifest.count(b"file "), 1)
        self.assertIn((base + "1.wav").encode(), manifest)

    def test_one_sound(self):
        s = sounds([tone(1, 50, 11, gain=-6.0, cents=-1200.0), box(50, 0, [1], gain=-6.0)], {"Play_a": [1]}, {11: (880, 0.5)})
        (a,), on, limit = s.event("play_A")
        self.assertEqual((on, limit), (False, 0))
        self.assertAlmostEqual(len(a) / sound.RATE, 1.0, places=2)         # an octave down is twice as long
        self.assertAlmostEqual(pitch(a), 440, delta=2)
        self.assertAlmostEqual(float(np.abs(a).max()), 0.5 * 10 ** (-12 / 20), places=2)          # its own and its parent's volume

    def test_variants_and_delay(self):
        t = {11: (300, 0.2), 12: (600, 0.3), 13: (900, 0.4)}
        s = sounds([box(5, 0, [1, 2, 3])] + [tone(i, 5, 10 + i) for i in (1, 2, 3)], {"Play_b": [(0x0403, 5, {sound.DELAY: 500})]}, t)
        got, on, _ = s.event("Play_b")
        self.assertFalse(on)
        self.assertEqual([round(len(a) / sound.RATE, 1) for a in got], [0.7, 0.8, 0.9])
        self.assertEqual(float(np.abs(got[0][:sound.RATE // 2 - 9]).max()), 0)

    def test_a_loop_keeps_its_length(self):
        s = sounds([tone(1, 0, 11, repeats=0)], {"Play_c": [1]}, {11: (441, 2.0)})
        (a,), on, _ = s.event("Play_c")
        self.assertTrue(on)
        self.assertEqual(len(a), 2 * sound.RATE)

    def test_sequence_without_end(self):
        t = {11: (300, 1.0), 12: (600, 1.0)}
        s = sounds([box(5, 0, [1, 2], loops=0, ms=200.0, fade=1, mode=1, on=1, order=[2, 1]), tone(1, 5, 11), tone(2, 5, 12)],
                   {"Play_d": [5, (0x0103, 5, {sound.DELAY: 15000})]}, t)
        (a,), on, limit = s.event("Play_d")
        self.assertEqual((on, limit, len(a)), (True, 15.0, int(sound.LOOP * sound.RATE)))
        r = sound.RATE
        self.assertAlmostEqual(pitch(a[int(0.3 * r):int(0.7 * r)]), 600, delta=4)                  # the list's order, not the numbers'
        self.assertAlmostEqual(pitch(a[int(1.1 * r):int(1.5 * r)]), 300, delta=4)                  # each cross-fade takes 0.2 s off
        self.assertLess(abs(float(a[0] - a[-1])), 0.1)

    def test_an_event_that_ends_its_own_sound(self):
        s = sounds([box(50, 0, [1]), tone(1, 50, 11, repeats=0), tone(2, 0, 12)],
                   {"Play_f": [(0x0403, 1, {sound.FADE: 500}), (0x0103, 50, {sound.DELAY: 1000, sound.FADE: 2000}), (0x0103, 2, {sound.DELAY: 200})],
                    "Play_g": [(0x0103, 1, {sound.FADE: 500}), 1]}, {11: (440, 1.0), 12: (300, 1.0)})
        (a,), on, limit = s.event("Play_f")
        self.assertEqual((on, limit, len(a)), (False, 0, 3 * sound.RATE))
        loud = lambda t: float(np.abs(a[int(t * sound.RATE):][:200]).max())
        self.assertAlmostEqual(loud(0.25), 0.25, delta=0.02)               # fades in
        self.assertAlmostEqual(loud(0.9), 0.5, delta=0.01)                 # the other stop is for something else
        self.assertAlmostEqual(loud(2), 0.25, delta=0.02)                  # and out
        self.assertTrue(s.event("Play_g")[1])                              # a stop at once ends an earlier one, not this one

    def test_layers_play_together(self):
        s = sounds([layer(9, 0, [1, 2]), tone(1, 9, 11), tone(2, 9, 12, repeats=0)], {"Play_e": [9]}, {11: (300, 0.5), 12: (2000, 1.0)})
        (a,), on, _ = s.event("Play_e")
        self.assertTrue(on)
        p = np.abs(np.fft.rfft(a[2000:8000] * np.hanning(6000)))
        self.assertEqual({round(k * sound.RATE / 6000, -2) for k in np.nonzero(p > p.max() * 0.4)[0]}, {300.0, 2000.0})

    def test_unknown(self):
        got, note = sound.files(sounds([], {}, {}), "Play_none")
        self.assertEqual(list(got.values()), [b"loop 0\n"])
        self.assertIn("Play_none", note)


@unittest.skipUnless(TOOL, "SWFX_TOOL is not set")
class Core(unittest.TestCase):
    def test_reports(self):
        import subprocess, tempfile
        top = ("<f name='_fx3DSoundList'><e>" + item("a", _fxResourceName="Play_a,Stop_a") + "</e></f>")
        with tempfile.TemporaryDirectory() as d:
            p = os.path.join(d, "x.fxspec")
            pathlib.Path(p).write_bytes(effect(top=top))
            out = subprocess.run([TOOL, "draw", p, f"files={d}", "all=1", "seconds=1", "stop=0.5", "step=0.1"], capture_output=True, timeout=20).stdout.decode()
        lines = [ln.split()[1:] for ln in out.splitlines() if ln.startswith("   sound")]
        self.assertEqual(lines[0], ["Play_a,Stop_a", "0.100", "begins"])
        self.assertEqual({x[2] for x in lines[1:]}, {"plays"})
        self.assertEqual(len(lines), 5)


del Draw
if __name__ == "__main__":
    unittest.main()
