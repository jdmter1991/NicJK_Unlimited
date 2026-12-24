"""The particle core, the packer and the names that both sides give a material, on made-up files (no game data).

The core's part runs when SWFX_TOOL names its test program (codemp/swtorfx/swfx_tool.cpp).
"""
import math
import io, json, os, pathlib, struct, subprocess, sys, tempfile, unittest, zipfile

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[2]))
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import numpy as np  # noqa: E402
from PIL import Image  # noqa: E402
from swtorfx import graph, pack, prt, tor  # noqa: E402
from swtorfx.fxspec import FxSpec  # noqa: E402
from test_graph import effect, item, table  # noqa: E402

TOOL = os.environ.get("SWFX_TOOL")
BIT = dict(ParticleType="BILLBOARD_POINT", LifeSpan="0.25", Size2D="1", TextureName=r"\art\fx\texture\x.dds", SourceBlend="D3DBLEND_SRCALPHA",
           DestBlend="D3DBLEND_ONE", BloomMode="NONE", OrientationAxis="XYZ")
EMIT = dict(ParticleType="BASIC_EMITTER", EmitSpec="/art/fx/particles/bit.prt", EmitFrequency="0.1", NumberToEmit="1", MaxActiveEmissions="1000",
            LinkChildren="false", EmitterShape="Point", UpdateRate="NORMAL")


def particle(base, **kw):
    return ("Version=3\r\n[SETTINGS]\r\n" + "".join(f"  .{k}={v}\r\n" for k, v in {**base, **kw}.items())).encode()


@unittest.skipUnless(TOOL, "SWFX_TOOL is not set")
class Draw(unittest.TestCase):
    def draw(self, spec, emit=None, bit=None, *args):
        """{seconds: [the fields of each sprite]}"""
        with tempfile.TemporaryDirectory() as d:
            d = pathlib.Path(d)
            (d / "x.fxspec").write_bytes(spec)
            (d / "art__fx__particles__emit.prt").write_bytes(particle(EMIT, **(emit or {})))
            (d / "art__fx__particles__bit.prt").write_bytes(particle(BIT, **(bit or {})))
            r = subprocess.run([TOOL, "draw", str(d / "x.fxspec"), f"files={d}", "all=1", "seconds=1", "stop=9", *args], capture_output=True, timeout=20)
        out, now = {}, None
        for ln in r.stdout.decode().splitlines():
            f = ln.split()
            if ln.startswith("   ") and f[0].endswith(".prt"):
                now.append(dict(x=float(f[1]), y=float(f[2]), z=float(f[3]), w=float(f[5]), a=float(f[13]), cell=f[15], gone=float(f[18]) if len(f) > 18 else None))
            elif "sprites" in ln:
                now = out[round(float(f[0]), 3)] = []
        self.assertNotIn(b"problem", r.stdout)
        return out

    def one(self, **kw):
        return effect(emitters=[item("e", _fxResourceName="/art/fx/particles/emit.prt", **kw)])

    def counts(self, *a, **kw):
        return {t: len(s) for t, s in self.draw(*a, **kw).items()}

    def test_interval_and_life(self):
        # born at 0, 0.1, 0.2 ... and gone after 0.25 s, whatever the frame rate
        for step in ("0.05", "0.01", "0.25"):
            c = self.counts(self.one(), None, None, "step=" + step)
            self.assertEqual({t: c[t] for t in (0.25, 0.5, 0.75)}, {0.25: 2, 0.5: 3, 0.75: 2}, step)

    def test_dissolves(self):
        """The threshold of the second picture runs over the life; one without a picture or without a threshold has none."""
        kw = dict(TextureName2="/art/fx/texture/y.dds", AlphaTestReference="[0:0:L][1:1:L]O")
        once = dict(MaxActiveEmissions="1", EmitFrequency="0.5")
        s = self.draw(self.one(), once, kw, "step=0.05")
        self.assertEqual([round(s[t][0]["gone"], 2) for t in (0.05, 0.1, 0.2)], [0.2, 0.4, 0.8])
        for less in (dict(kw, TextureName2=""), dict(kw, AlphaTestReference=""), dict(kw, UseSoftParticles="true")):
            self.assertIsNone(self.draw(self.one(), once, less, "step=0.05")[0.1][0]["gone"])

    def test_aim_and_back(self):
        """NICJK_AIM: what a cutscene puts far ahead of the caster goes to the target, bolts that stand out from him turn to it."""
        far = self.one(_fxAttachTo="CASTER", _fxAttachPosition="(0.3,0,1.08)")
        at = lambda *a: [round(self.draw(far, dict(MaxActiveEmissions="1"), None, "step=0.05", *a)[0.1][0][k], 2) for k in "xyz"]
        plain, aimed = at("distance=2"), at("distance=2", "NICJK_AIM=0.12")
        self.assertEqual((plain[0], plain[2]), (0.3, 1.08))
        self.assertEqual((aimed[0], aimed[2]), (0.12, 2))

    def test_most_at_once(self):
        self.assertEqual(max(self.counts(self.one(), dict(EmitFrequency="0.01", MaxActiveEmissions="4")).values()), 4)

    def test_the_next_one_comes_when_the_last_dies(self):
        for life in ("0.2", "0.35"):
            for step in ("0.05", "0.03", "0.3"):
                c = self.counts(self.one(), dict(EmitFrequency=life, MaxActiveEmissions="1"), dict(LifeSpan=life), "step=" + step)
                self.assertEqual(set(c.values()), {1}, (life, step))

    def test_run_up(self):
        # one born every 0.05 s that lives for half a second; the emitter itself lives for a tenth, counted from the beginning of the effect
        for step in ("0.05", "0.025"):
            c = self.counts(self.one(), dict(RunUp="true", LifeSpan="0.1", EmitFrequency="0.05"), dict(LifeSpan="0.5"), "step=" + step)
            self.assertEqual([c.get(t, 0) for t in (0.05, 0.1, 0.3, 0.5, 0.55)], [9, 9, 5, 1, 0], step)        # one born on the edge of a frame shows in the next
            # as many as there may be: the next three when the first three die
            c = self.counts(self.one(), dict(RunUp="true", LifeSpan="0.1", EmitFrequency="0.05", NumberToEmit="3", MaxActiveEmissions="3"), dict(LifeSpan="0.5"), "step=" + step)
            self.assertEqual([c.get(t, 0) for t in (0.05, 0.3, 0.45, 0.55)], [3, 3, 3, 0], step)
            # one that emits more seldom than its particles live begins with an emission, and so does one that emits once
            for gap in ("0.6", "0.5", "999"):
                c = self.counts(self.one(), dict(RunUp="true", LifeSpan="0.1", EmitFrequency=gap), dict(LifeSpan="0.5"), "step=" + step)
                self.assertEqual([c.get(t, 0) for t in (0.05, 0.45, 0.55)], [1, 1, 0], (step, gap))

    def test_the_clock_of_an_emitter_begins_after_the_run_up(self):
        # its own curves run over its own life, so all of the run-up has the values of its beginning
        still = dict(EmitterShape="Spray", SprayAngle="0", EmitFrequency="0.1", LifeSpan="0.5")
        bit = dict(LifeSpan="0.5")
        z = lambda **kw: {t: sorted(round(s["z"], 2) for s in f) for t, f in self.draw(self.one(), {**still, **kw}, bit).items()}
        slower = "[0:(0,0,4):L][1:(0,0,0):L]O"
        a, b = z(InitialParticleVelocity=slower), z(InitialParticleVelocity=slower, RunUp="true")
        self.assertEqual(b[0.05], [0.2, 0.6, 1.0, 1.4, 1.8])                                                      # the four from before all fly at 4 a second
        for t, f in a.items():
            self.assertTrue(set(f) <= set(b.get(t, ())), (t, f, b.get(t)))                                         # those born since then fly as without it
        # and its frequency stays that of the beginning, so that an emission falls on the beginning itself
        faster = "[0:0.1:L][1:0.02:L]O"
        a, b = (z(EmitFrequency=faster, InitialParticleVelocity="(0,0,1)", RunUp=r) for r in ("false", "true"))
        self.assertEqual(b[0.05], [0.05, 0.15, 0.25, 0.35, 0.45])
        for t, f in a.items():
            self.assertTrue(set(f) <= set(b.get(t, ())), (t, f, b.get(t)))
        # one that nothing ends has no such beginning: it has been running, and its curves with it
        for own in ("", "0"):
            self.assertEqual(z(InitialParticleVelocity=slower + ";0.4", RunUp="true", LifeSpan=own)[0.05], [0, 0, 0.25, 0.7, 1.35])       # born with 0, 0, 1, 2 and 3 a second

    def test_a_share_of_the_births(self):
        bit = dict(LifeSpan="0.3", InitialVelocity="<1,2>")
        full = self.draw(self.one(), dict(EmitFrequency="0.02"), bit)
        for share, part in (("0.5", 0.5), ("0.75", 0.75)):
            some = self.draw(self.one(), dict(EmitFrequency="0.02"), bit, "share=" + share)
            for t in (0.3, 0.6, 0.9):
                self.assertTrue(all(x in full[t] for x in some[t]))             # those that are left look and move as before
                self.assertAlmostEqual(len(some[t]), len(full[t]) * part, delta=1)
        # emitters that never have more than four are cues, and keep all
        for emit in (dict(EmitFrequency="0.02", MaxActiveEmissions="4"), dict(EmitFrequency="999", NumberToEmit="4")):
            self.assertEqual(self.draw(self.one(), emit, bit, "share=0.5"), self.draw(self.one(), emit, bit))
        self.assertEqual(self.counts(self.one(), dict(EmitFrequency="999", NumberToEmit="5"), bit, "share=0.5")[0.05], 3)

    def test_life_of_an_emitter(self):
        # 0 and nothing both mean "until it is stopped"
        self.assertGreater(self.counts(self.one(), dict(LifeSpan="0"))[0.95], 0)
        self.assertGreater(self.counts(self.one(), dict(LifeSpan=""))[0.95], 0)
        self.assertNotIn(0.95, {t for t, n in self.counts(self.one(), dict(LifeSpan="0.3")).items() if n})

    def test_many_at_once(self):
        c = self.counts(self.one(), dict(EmitFrequency="999", NumberToEmit="7"))
        self.assertEqual((c[0.05], c.get(0.5, 0)), (7, 0))

    def test_by_distance(self):
        # 1 unit in 1 s, 10 metres a unit, 4 a metre: 40 on the way, spread evenly along it
        go = self.one(_fxAttachTo="NOTHING", _fxStartLoc="CASTER", _fxTargetName="TARGET", _fxSpeed="1", _fxTolerance="0")
        s = self.draw(go, dict(EmitFrequency="999", MinParticlesPerMeter="4"), dict(LifeSpan="5"), "distance=2", "step=0.2")[1.0]
        z = sorted(x["z"] for x in s)
        self.assertAlmostEqual(len(z), 40, delta=2)
        self.assertLess(max(b - a for a, b in zip(z[1:], z[2:])), 0.05)

    def test_linked_particles_go_along(self):
        go = self.one(_fxAttachTo="NOTHING", _fxStartLoc="CASTER", _fxTargetName="TARGET", _fxSpeed="1", _fxTolerance="0")
        for linked, spread in (("true", 0), ("false", 0.1)):
            z = [x["z"] for x in self.draw(go, dict(LinkChildren=linked), None, "distance=2")[0.95]]
            self.assertAlmostEqual(max(z) - min(z), spread * (len(z) - 1), delta=0.02, msg=linked)

    def test_curves_and_flipbook(self):
        s = self.draw(self.one(), dict(EmitFrequency="999"), dict(LifeSpan="1", Size2D="[0:0:L][1:2:L]O", ResizeEachUpdate="true", RowSize="4", ColumnSize="2",
                      StartFrame="7", FrameMoveDirection="-1", AnimationSpeed="0.1", DiffuseColor="[0:#1,1,1,1:L][1:#1,1,1,0:L]O"), "step=0.05")
        a = s[0.55][0]
        self.assertAlmostEqual(a["w"], 2.2, places=2)                                                    # Size2D goes from the middle to the edge
        self.assertAlmostEqual(a["a"], 0.45, places=2)
        self.assertEqual(a["cell"], "2>1")

    def test_hide_takes_the_particles_along(self):
        for how, left in (("HIDE", 0), ("NORMAL", 2)):
            c = self.counts(self.one(_fxHowToStop=how), None, None, "stop=0.5", "step=0.05")
            self.assertEqual(c.get(0.55, 0), left, how)

    def test_nested_emitters_end(self):
        d = {"EmitSpec": "/art/fx/particles/emit.prt"}
        self.assertLess(max(self.counts(self.one(), d).values(), default=0), 4097)          # it emits itself: bounded, no hang


RIBBON = dict(DoTrail="true", TrailDecay="0.5", TrailVertex1="(0,0.1,0)", TrailVertex2="(0,-0.1,0)", TrailColor1="#0,0,0,0", TrailColor2="#0,0,0,0",
              TrailColor3="#1,0.5,0,1", TrailColor4="#1,0.5,0,1", TrailTexture=r"\art\fx\texture\trail\t.dds", LifeSpan="5")


@unittest.skipUnless(TOOL, "SWFX_TOOL is not set")
class Ribbons(unittest.TestCase):
    def frames(self, how="NORMAL", emit=None, bit=None, *args, **part):
        go = effect(emitters=[item("e", _fxResourceName="/art/fx/particles/emit.prt", _fxHowToStop=how, _fxAttachTo="NOTHING", _fxStartLoc="CASTER",
                                   _fxTargetName="TARGET", _fxSpeed="1", _fxTolerance="0", **part)])
        with tempfile.TemporaryDirectory() as d:
            d = pathlib.Path(d)
            (d / "x.fxspec").write_bytes(go)
            (d / "art__fx__particles__emit.prt").write_bytes(particle(EMIT, **{"EmitFrequency": "999", "LinkChildren": "true", **(emit or {})}))
            (d / "art__fx__particles__bit.prt").write_bytes(particle(BIT, **{**RIBBON, **(bit or {})}))
            r = subprocess.run([TOOL, "draw", str(d / "x.fxspec"), f"files={d}", "all=2", "step=0.02", "distance=9", *args], capture_output=True, timeout=20)
        return {round(f["t"], 2): f["ribbons"] for f in map(json.loads, r.stdout.decode().splitlines())}

    def test_it_reaches_back_as_far_as_the_particle_flew_in_that_time(self):
        for step in ("step=0.02", "step=0.1"):
            (_, _, p), = self.frames("NORMAL", None, None, "seconds=1.05", "stop=9", step)[1.0]
            head, tail = p[0], p[-1]
            self.assertAlmostEqual(head[2], 1.0, delta=0.03, msg=step)                          # 1 unit a second
            self.assertAlmostEqual(head[2] - tail[2], 0.5, delta=0.03, msg=step)
            self.assertEqual((head[6], tail[6]), (1, 0))
            self.assertEqual((head[1], head[4]), (0.1, -0.1))                                   # its two edges
            self.assertEqual((head[7:11], tail[7:11]), ([1, 0.5, 0, 1], [0, 0, 0, 0]))
            self.assertTrue(all(a[2] >= b[2] and a[6] >= b[6] for a, b in zip(p, p[1:])))
            self.assertLess(len(p), 60)

    def test_it_fades_after_the_particle(self):
        for how, life, there in (("NORMAL", "0.3", True), ("HIDE", "5", False)):
            f = self.frames(how, None, dict(LifeSpan=life), "seconds=1.5", "stop=0.3" if how == "HIDE" else "stop=9")
            self.assertEqual(bool(f.get(0.5)), there, how)
            self.assertFalse(f.get(0.9), how)

    def test_tint_and_length_over_its_life(self):
        grow = dict(LifeSpan="1", AnimatedTintColor="[0:#1,1,1,1:L][1:#0,0,0,1:L]O", TrailLengthModifier="[0:1:L][1:0:L]O")
        (_, _, p), = self.frames("NORMAL", None, grow, "seconds=0.9", "stop=9")[0.8]
        self.assertAlmostEqual(p[0][2] - p[-1][2], 0.1, delta=0.03)                              # a fifth of half a second
        np.testing.assert_allclose(p[0][7:11], [0.2, 0.1, 0, 1], atol=0.03)

    def test_a_length_that_is_random_or_changes(self):
        same = [self.frames("NORMAL", None, dict(TrailDecay=d), "seconds=1.05", "stop=9") for d in ("0.5", "<0.5,0.5,1,0>", "[0:0.5:L][1:0.5:L]O")]
        self.assertTrue(same[0][1.0])
        self.assertEqual(same[0], same[1])
        self.assertEqual(same[0], same[2])
        # a second at its birth and nothing at its end
        f = self.frames("NORMAL", None, dict(LifeSpan="1", TrailDecay="[0:1:L][1:0:L]O"), "seconds=0.95", "stop=9")
        for t, long in ((0.3, 0.3), (0.6, 0.4), (0.8, 0.2)):
            (_, _, p), = f[t]
            self.assertAlmostEqual(p[0][2] - p[-1][2], long, delta=0.03, msg=t)
        # each particle has a length of its own; one below nothing has no ribbon
        many = self.frames("NORMAL", dict(NumberToEmit="8"), dict(TrailDecay="<0.1,0.9,2,0>"), "seconds=1.05", "stop=9")[1.0]
        self.assertEqual(len({round(p[0][2] - p[-1][2], 2) for _, _, p in many}), 8)
        few = self.frames("NORMAL", dict(NumberToEmit="40"), dict(TrailDecay="<-1,1,4,0>"), "seconds=1.05", "stop=9")[1.0]
        self.assertTrue(5 < len(few) < 35, len(few))

    def test_edges_that_are_random_or_change(self):
        # both edges have the same text here, as in 27 files of the game: each gets a number of its own, or there would be no width
        same = "(0,<-0.1,0.1,1,0>,0)"
        many = self.frames("NORMAL", dict(NumberToEmit="8"), dict(TrailVertex1=same, TrailVertex2=same), "seconds=0.55", "stop=9")[0.5]
        wide = {round(abs(p[0][1] - p[0][4]), 4) for _, _, p in many}
        self.assertEqual(len(wide), 8)
        self.assertGreater(min(wide), 0)
        self.assertTrue(all(len({round(q[1] - q[4], 4) for q in p}) == 1 for _, _, p in many))                 # the same along all of it
        # from nothing to its width at 0.4 of the life and back: the widest place stays where it was laid
        f = self.frames("NORMAL", None, dict(LifeSpan="1", TrailVertex1="[0:(0,0,0):S][0.4:(0.016,0,0):S][1:(0,0,0):L]O", TrailVertex2="(0,0,0)"), "seconds=0.95", "stop=9")
        self.assertAlmostEqual(f[0.4][0][2][0][0], 0.016, delta=0.0002)
        self.assertLess(f[0.8][0][2][0][0], 0.005)
        widest = max(f[0.8][0][2], key=lambda q: q[0])
        self.assertAlmostEqual(widest[2], 0.4, delta=0.03)

    def test_colours_that_change(self):
        f = self.frames("NORMAL", None, dict(LifeSpan="1", TrailColor3="[0:#1,1,1,1:L][1:#0,0,0,1:L]O", TrailColor1=""), "seconds=0.95", "stop=9")
        for t in (0.3, 0.7):
            (_, _, p), = f[t]
            np.testing.assert_allclose(p[0][7:11], [1 - t, 1 - t, 1 - t, 1], atol=0.03)
        self.assertEqual(p[-1][10], 0)                                                                        # left empty: gone at the old end

    def test_a_part_makes_its_ribbons_longer(self):
        long = lambda decay, more, *args: [p[0][2] - p[-1][2] for _, _, p in self.frames("NORMAL", None, dict(TrailDecay=decay, LifeSpan="20"), *args, _fxTrailDecayModifier=more)[1.0]]
        for more, want in (("1", 0.2), ("2", 0.4), ("0.5", 0.1), ("4", 0.8)):
            self.assertAlmostEqual(long("0.2", more, "seconds=1.05", "stop=9")[0], want, delta=0.025, msg=more)
        self.assertEqual(long("0.2", "0", "seconds=1.05", "stop=9"), [])
        # the game's largest is 200: ten seconds at most, in no more pieces than for twice the length
        (_, _, p), = self.frames("NORMAL", None, dict(TrailDecay="1", LifeSpan="20"), "seconds=12.05", "stop=99", "distance=20", _fxTrailDecayModifier="200")[12.0]
        self.assertAlmostEqual(p[0][2] - p[-1][2], 10, delta=0.15)
        self.assertLess(len(p), 100)

    def test_the_colour_of_the_weapon(self):
        """It takes the place of the own one, as bright as that was; the alpha stays. That is our rule, not one of the game's."""
        own = {"UseWeaponColor": "true", "WeaponColor_Red": "#1,0,0,1", "WeaponColor_Blue": "#0,0.25,1,0.5", "WeaponColor_White": "",
               "DiffuseColor": "#0.008,0.107,0.392,0.8", "TrailColor3": "#1,0.5,0,0.6", "TrailColor4": "#0.2,0.2,0.5,1", "AnimatedTintColor": "#0.5,0.25,0,1"}
        def colours(more, *args):
            with tempfile.TemporaryDirectory() as d:
                d = pathlib.Path(d)
                (d / "x.fxspec").write_bytes(effect(emitters=[item("e", _fxResourceName="/art/fx/particles/bit.prt", _fxAttachTo="NOTHING", _fxStartLoc="CASTER",
                                                                   _fxTargetName="TARGET", _fxSpeed="1", _fxTolerance="0")]))
                (d / "art__fx__particles__bit.prt").write_bytes(particle(BIT, **{**RIBBON, **own, **more}))
                r = subprocess.run([TOOL, "draw", str(d / "x.fxspec"), f"files={d}", "all=2", "step=0.05", "seconds=0.5", "distance=9", *args], capture_output=True, timeout=20)
            f = json.loads(r.stdout.decode().splitlines()[-1])
            p = f["ribbons"][0][2][0]
            return [[round(x, 3) for x in c] for c in (f["sprites"][0][14], p[7:11], p[11:15])]
        plain = [[0.008, 0.107, 0.392, 0.8], [0.5, 0.125, 0, 0.6], [0.1, 0.05, 0, 1]]
        for more, args in (({}, ()), ({}, ("WEAPONCOLOR=WHITE",)), ({}, ("WEAPONCOLOR=PINK",)), ({}, ("COLOR=RED",)), ({"UseWeaponColor": "false"}, ("WEAPONCOLOR=RED",))):
            self.assertEqual(colours(more, *args), plain, (more, args))
        self.assertEqual(colours({}, "WEAPONCOLOR=RED"), [[0.392, 0, 0, 0.8], [0.5, 0, 0, 0.6], [0.25, 0, 0, 1]])
        self.assertEqual(colours({}, "WEAPONCOLOR=BLUE"), [[0, 0.098, 0.392, 0.8], [0, 0.125, 0.5, 0.6], [0, 0.062, 0.25, 1]])

    def test_second_ribbon_and_none(self):
        two = self.frames("NORMAL", None, dict(DoSecondaryTrail="true", SecondaryTrailVertex1="(0.1,0,0)", SecondaryTrailVertex2="(-0.1,0,0)"), "seconds=0.4", "stop=9")[0.3]
        self.assertEqual([(r[2][0][0], r[2][0][1]) for r in two], [(0, 0.1), (0.1, 0)])
        self.assertEqual(self.frames("NORMAL", None, dict(DoTrail="false"), "seconds=0.4", "stop=9")[0.3], [])


DUMMY = r"\art\fx\particles\fxtemplate_dummy_point.prt"
STILL = dict(EmitFrequency="999", LinkChildren="true")                          # one particle that hangs on its part


@unittest.skipUnless(TOOL, "SWFX_TOOL is not set")
class Moves(unittest.TestCase):
    """Transformers, arcs, attachers, faders, inherited scale and models. The expected places are worked out by hand."""
    def frames(self, emitters=(), lists=None, emit=None, bit=None, *args):
        lst = "".join(f"<f name='{k}'>" + "".join(f"<e>{x}</e>" for x in v) + "</f>" for k, v in (lists or {}).items())
        with tempfile.TemporaryDirectory() as d:
            d = pathlib.Path(d)
            (d / "x.fxspec").write_bytes(effect(emitters=emitters, top=lst))
            (d / "art__fx__particles__emit.prt").write_bytes(particle(EMIT, **(STILL if emit is None else emit)))
            (d / "art__fx__particles__bit.prt").write_bytes(particle(BIT, **{"LifeSpan": "9", **(bit or {})}))
            for n, f in getattr(self, "more", {}).items():                       # further particle files and effects of a test
                if isinstance(f, bytes):
                    (d / f"art__fx__fxspec__{n}.fxspec").write_bytes(f)
                else:
                    (d / f"art__fx__particles__{n}.prt").write_bytes(particle({}, **f))
            r = subprocess.run([TOOL, "draw", str(d / "x.fxspec"), f"files={d}", "all=2", "step=0.05", "seconds=1.01", "stop=9", "distance=2", *args], capture_output=True, timeout=20)
        return {round(f["t"], 2): f for f in map(json.loads, r.stdout.decode().splitlines())}

    def part(self, name="e", **kw):
        return item(name, **{"_fxResourceName": "/art/fx/particles/emit.prt", "_fxAttachTo": "CASTER", **kw})

    def change(self, name="t", asset="e", **kw):
        only = {"_trIgnorePosition": "true", "_trIgnoreRotation": "true", "_trIgnoreScale": "true"}
        return item(name, sdelay=kw.pop("sdelay", ""), **{"_fxAssetName": asset, "_trDuration": "0:00:00.400", **only, **kw})

    def place(self, frame):
        (s,), = [frame["sprites"]]
        return [round(x, 3) for x in s[5]]

    def test_transformer_moves_and_what_it_did_stays(self):
        f = self.frames([self.part()], {"_fxTransformerList": [self.change(_trIgnorePosition="false", _trStartPosition="(0,1,0)", _trTargetPosition="(0,3,0)")]})
        self.assertEqual([self.place(f[t])[1] for t in (0.1, 0.2, 0.4, 1.0)], [1.5, 2, 3, 3])

    def test_transformer_there_and_back(self):
        go = dict(_trIgnorePosition="false", _trTargetPosition="(0,1,0)", _trReverse="true", _trRepeatCount="2", _trDuration="0:00:00.200")
        f = self.frames([self.part()], {"_fxTransformerList": [self.change(**go)]})
        self.assertEqual([self.place(f[t])[1] for t in (0.1, 0.2, 0.3, 0.4, 0.8)], [0.5, 1, 0.5, 0, 0])
        f = self.frames([self.part()], {"_fxTransformerList": [self.change(**{**go, "_trReverse": "false"})]})
        self.assertEqual([self.place(f[t])[1] for t in (0.1, 0.3, 0.4, 0.8)], [0.5, 0.5, 1, 1])

    def test_offsets_of_two_transformers_add_up(self):
        two = [self.change(n, _trIgnorePosition="false", _trUseOffsetPosition="true", _trOffsetPosition=v) for n, v in (("a", "(1,0,0)"), ("b", "(0,2,0)"))]
        f = self.frames([self.part(_fxAttachPosition="(0,0,1)")], {"_fxTransformerList": two})
        self.assertEqual((self.place(f[0.2]), self.place(f[1.0])), ([0.5, 1, 1], [1, 2, 1]))

    def test_particles_of_the_first_moment_are_born_where_the_transformer_puts_the_part(self):
        f = self.frames([self.part()], {"_fxTransformerList": [self.change(_trIgnorePosition="false", _trStartPosition="(0,5,0)", _trTargetPosition="(0,9,0)")]},
                        dict(EmitFrequency="999", LinkChildren="false"))
        self.assertEqual(self.place(f[0.5]), [0, 5, 0])

    def test_scale_is_passed_on(self):
        grow = {"_fxTransformerList": [self.change(asset="d", _trIgnoreScale="false", _trStartScale="(1,1,1)", _trTargetScale="(3,3,3)")]}
        for more, wide, high in (({}, 6, 3), ({"_fxOffsetScaleInfluence": "0"}, 6, 1), ({"_fxParticleScaleInfluence": "0"}, 2, 3), ({"_fxScale": "(2,2,2)"}, 12, 3)):
            f = self.frames([item("d", _fxResourceName=DUMMY, _fxAttachTo="CASTER"), self.part(_fxAttachTo="d", _fxAttachPosition="(0,1,0)", **more)], grow)
            s, = f[1.0]["sprites"]
            self.assertEqual((round(s[9], 3), round(s[5][1], 3)), (wide, high), more)

    def test_values_for_fields(self):
        on = dict(extra=table(AT_size="_fxScale", AT_bone="_fxAttachBone", AT_fast="_fxSpeed"), _fxCheckDynData="true")
        go = [self.part(_fxScale="(2,2,2)", **on)]
        size = lambda *a: round(self.frames(go, None, None, None, *a)[0.1]["sprites"][0][9], 3)
        self.assertEqual((size(), size("@size=(3,3,3)"), size("@size=.5,.5,.5,\r\n"), size("@Size=(3,3,3)")), (4, 6, 1, 4))
        hand = "bone=hand:0,1,0"
        self.assertEqual([self.place(self.frames(go, None, None, None, hand, *a)[0.1]) for a in ((), ("@bone=hand",), ("@bone=claw,hand\r\n",), ("@bone=claw",))],
                         [[0, 0, 0], [0, 1, 0], [0, 1, 0], [0, 0, 0]])
        fly = [self.part(_fxAttachTo="NOTHING", _fxStartLoc="CASTER", _fxTargetName="TARGET", _fxSpeed="1", _fxTolerance="0", **on)]        # read before anything runs
        self.assertEqual([self.place(self.frames(fly, None, None, None, *a)[0.5]) for a in ((), ("@fast=2",))], [[0, 0, 0.5], [0, 0, 1]])

    def test_attacher(self):
        to = lambda where: {"_fxAttacherList": [item("a", sdelay="0:00:00.200", _fxAttachThis="e", _fxAttachTo=where)],
                            "_fxTransformerList": [self.change(asset="d", _trIgnorePosition="false", _trTargetPosition="(0,0,1)")]}
        parts = [item("d", _fxResourceName=DUMMY, _fxAttachTo="CASTER"), self.part(_fxAttachTo="d")]
        self.assertEqual([self.place(self.frames(parts, to("TARGET"))[t]) for t in (0.1, 0.5)], [[0, 0, 0.25], [0, 0, 2]])
        for step in ("step=0.05", "step=0.1", "step=0.5"):                                              # let go: it stays where it was at that moment
            self.assertEqual(self.place(self.frames(parts, to("NOTHING"), None, None, step)[0.5]), [0, 0, 0.5], step)

    def test_arc(self):
        arc = {"_fxTransformArcList": [item("arc", _fxAssetName="e", _fxStartLoc="CASTER", _fxTargetLoc="TARGET", _fxDuration="0:00:00.400", _fxArcSize="0.5")]}
        f = self.frames([self.part(), self.part("top", start="ONTRANSFORMARCAPEX", of="arc", sof="M"), self.part("end", start="ONTARGETACHIEVED", of="arc", sof="M")], arc)
        self.assertEqual([self.place({"sprites": f[t]["sprites"][:1]}) for t in (0.1, 0.2, 0.4)], [[0, 0.375, 0.5], [0, 0.5, 1], [0, 0, 2]])
        self.assertEqual([len(f[t]["sprites"]) for t in (0.1, 0.25, 0.45)], [1, 2, 3])

    def test_an_arc_turns_the_part(self):
        # what hangs a metre in front of it lies along the arc: at a quarter of the way (0,1,2), at the end (0,-2,2), where it stays
        def ahead(**kw):
            arc = {"_fxTransformArcList": [item("arc", _fxAssetName="e", _fxStartLoc="CASTER", _fxTargetLoc="TARGET", _fxDuration="0:00:00.400", _fxArcSize="0.5", **kw)]}
            f = self.frames([self.part(), self.part("k", _fxAttachTo="e", _fxAttachPosition="(0,0,1)")], arc)
            return [[round(b - a, 3) for a, b in zip(*(s[5] for s in f[t]["sprites"]))] for t in (0.1, 0.4, 0.9)]
        self.assertEqual(ahead(_fxRotateWithArc="true"), [[0, 0.447, 0.894], [0, -0.707, 0.707], [0, -0.707, 0.707]])
        self.assertEqual(ahead(_fxRotateWithArc="false"), [[0, 0, 1]] * 3)

    def test_pivot(self):
        # -1 stands on the lower edge, as the strikes of SWTOR's Dark Force Blast do in its cutscene: half a height up, not a whole one
        for value, moved in (("-1", -0.5), ("1", 0.5), ("0.5", 0.25), ("0", 0)):
            s, = self.frames([self.part()], None, None, dict(VPivotOffset=value))[0.1]["sprites"]
            self.assertEqual(round(s[13], 4), moved, value)

    def test_an_arc_to_something_that_flies_away_gets_its_bends_as_it_grows(self):
        # built when both ends were in one place; without new control points it stayed a straight line
        fly = item("d", _fxResourceName=DUMMY, _fxAttachTo="NOTHING", _fxStartLoc="CASTER", _fxTargetName="TARGET", _fxSpeed="2", _fxTolerance="0")
        zap = item("z", _fxTextureName="art/fx/texture/arc", _fxAttachTo="CASTER", _fxTargetName="d", _fxEnvelopeShape="[0:0:L][0.5:1:L][1:0:L]O", _fxEnvelopeMinRadius="0.2",
                   _fxEnvelopeMaxRadius="0.2", _fxCPointSpacing="0.25", _fxTessellationDist="0.05", _fxCPointRecreateTime="10", _fxCPointTension="1")
        for step in ("step=0.05", "step=0.01"):
            f = self.frames([fly], {"_fxLightningList": [zap]}, None, None, step)
            points = f[0.8]["strips"][0][-1]
            self.assertGreater(max(math.hypot(p[0], p[1]) for p in points), 0.1, step)

    def test_control_points_travel_along_the_arc(self):
        zap = dict(_fxTextureName="art/fx/texture/arc", _fxAttachTo="CASTER", _fxTargetName="TARGET", _fxEnvelopeShape="1", _fxEnvelopeMinRadius="0.2", _fxEnvelopeMaxRadius="0.2",
                   _fxCPointSpacing="0.5", _fxTessellationDist="0.02", _fxEnvelopeDepthAmt="0", _fxCPointRecreateTime="10", _fxCPointTension="1")
        for speed, way in (("0", 0), ("0.5", 0.25)):                                                    # the same bends, 0.5 s later
            f = self.frames([], {"_fxLightningList": [item("z", _fxCPointTravelDistPerSec=speed, **zap)]})
            a, b = (np.array([p[:3] for p in f[t]["strips"][0][-1]]) for t in (0.3, 0.8))
            z = np.arange(0.55, 1.2, 0.02)
            off = [np.interp(z, a[:, 2], a[:, k]) - np.interp(z + way, b[:, 2], b[:, k]) for k in (0, 1)]
            self.assertGreater(np.ptp(a[:, 0]), 0.1)
            self.assertLess(np.abs(off).max(), 0.02, speed)

    def test_envelope_length(self):
        # a shape that repeats has a length of its own; one that runs once is stretched over the whole arc
        far = {}
        for end in "OL":
            zap = item("z", _fxTextureName="art/fx/texture/arc", _fxAttachTo="CASTER", _fxTargetName="TARGET", _fxEnvelopeShape="[0:0:L][0.5:1:L][1:0:L]" + end, _fxEnvelopeLength="1",
                       _fxEnvelopeMinRadius="0.1", _fxEnvelopeMaxRadius="0.1", _fxCPointSpacing="0.1", _fxTessellationDist="0.05", _fxEnvelopeDepthAmt="0", _fxCPointRecreateTime="10", _fxCPointTension="1")
            points = self.frames([], {"_fxLightningList": [zap]})[0.2]["strips"][0][-1]
            far[end] = max(math.hypot(p[0], p[1]) for p in points if abs(p[2] - 1) < 0.03)
        self.assertGreater(far["O"], 0.05)
        self.assertLess(far["L"], 0.03)

    def test_random_width_is_smooth(self):
        # rolled at the bends of the arc and blended between them: rolled at each of its points, it would shear the picture into a comb
        zap = item("z", _fxTextureName="art/fx/texture/arc", _fxAttachTo="CASTER", _fxTargetName="TARGET", _fxLightningMinWidth="0.1", _fxLightningMaxWidth="0.1",
                   _fxLightningRandomWidthPercent="0.5", _fxCPointSpacing="0.4", _fxTessellationDist="0.001", _fxCPointRecreateTime="10")
        wide = [p[3] for p in self.frames([], {"_fxLightningList": [zap]})[0.2]["strips"][0][-1]]
        self.assertGreater(max(wide) - min(wide), 0.02)
        self.assertTrue(all(0.05 <= w <= 0.15 for w in wide))
        self.assertLess(max(abs(a - b) for a, b in zip(wide, wide[1:])), 0.008)

    def test_lightning_over_time(self):
        # the width of the envelope is a curve with its own time. The arc's ends are where the bones are
        zap = item("z", _fxTextureName="art/fx/texture/arc", _fxAttachTo="CASTER", _fxTargetName="TARGET", _fxEnvelopeShape="[0:0:L][0.5:1:L][1:0:L]O", _fxEnvelopeMinRadius="0.1", _fxEnvelopeMaxRadius="0.1", _fxCPointSpacing="0.2", _fxTessellationDist="0.1",
                   _fxEnvelopeWidthAmt="[0:0:S][0.5:1:S][1:1:L]O;1.0", _fxEnvelopeHeightAmt="0", _fxCPointRecreateTime="0.1")
        f = self.frames([], {"_fxLightningList": [zap]})
        for t, bright in ((0.2, 0), (0.7, 1)):
            points = f[t]["strips"][0][-1]
            self.assertEqual(([round(x, 3) for x in points[0][:3]], [round(x, 3) for x in points[-1][:3]]), ([0, 0, 0], [0, 0, 2]))
            self.assertEqual(max(abs(p[0]) for p in points) > 0.05, bool(bright), t)

    def test_light_runs_out_along_an_arc(self):
        # the start of the colour over the length moves from one length before the arc to its end: the light goes from the beginning to the end, not all at once
        zap = dict(_fxTextureName="art/fx/texture/arc", _fxAttachTo="CASTER", _fxTargetName="TARGET", _fxCPointSpacing="0.5", _fxTessellationDist="0.1",
                   _fxLightningLengthColor="[0:#1,1,1,1:L][1:#1,1,1,0:L]O", _fxTextureTileDist="2", _fxUVScrollRate="1")
        def look(**more):
            f = self.frames([], {"_fxLightningList": [item("z", **zap, **more)]})
            return {t: [f[t]["strips"][0][-1][i] for i in (0, 10, -1)] for t in (0.2, 0.7)}               # the first, the eleventh and the last of its 22 points
        a = look(_fxLightningLengthColorRampStart="[0:-1:L][1:1:L]O;1.0")
        np.testing.assert_allclose([[p[8] for p in a[t]] for t in (0.2, 0.7)], [[0.4, 0, 0], [1, 1.4 - 10 / 21, 0.4]], atol=0.03)
        a = look(_fxLightningLengthColorRange="[0:0:L][1:1:L]O;1.0")                                      # or it is laid over more and more of it
        np.testing.assert_allclose([[p[8] for p in a[t]] for t in (0.2, 0.7)], [[1, 0, 0], [1, 1 - 10 / 21 / 0.7, 0]], atol=0.03)
        # and with a positive scroll the picture goes the same way: what was at the beginning is further on later
        self.assertAlmostEqual(a[0.7][0][4] - a[0.2][0][4], -0.5, places=3)
        self.assertAlmostEqual(a[0.2][-1][4] - a[0.2][0][4], 1, places=3)

    def test_an_arc_can_begin_its_colour_anew_with_every_new_shape(self):
        # a colour that runs once: with the reset the arc flashes each time it finds a new shape, without it only at the beginning
        zap = dict(_fxTextureName="art/fx/texture/arc", _fxAttachTo="CASTER", _fxTargetName="TARGET", _fxCPointSpacing="0.2", _fxTessellationDist="0.1", _fxCPointRecreateTime="0.4",
                   _fxLightningDynamicColor="[0:#1,1,1,1:L][1:#1,1,1,0:L]O;0.2")
        for reset, late in (("true", 0.5), ("false", 0)):
            f = self.frames([], {"_fxLightningList": [item("z", _fxResetDynamicColorAtCPointRegenerate=reset, **zap)]})
            for t, bright in ((0.1, 0.5), (0.3, 0), (0.5, late), (0.7, 0), (0.9, late)):
                seen = max([p[8] for strip in f[t]["strips"] for p in strip[-1]] or [0])
                self.assertAlmostEqual(seen, bright, delta=0.01, msg=(reset, t))

    def test_a_part_that_hangs_on_its_goal_goes_along_with_it(self):
        # as the ball that a projectile carries: everything moves with 4, the ball flies with 2 and has 0.2 to go. The second part hangs on the first
        go = dict(_fxStartLoc="CASTER", _fxTargetName="TARGET", _fxSpeed="2", _fxTolerance="0", _fxStartLocOffset="(0,0.2,0)")
        f = self.frames([self.part(_fxAttachTo="TARGET", **go), self.part("b", _fxAttachTo="e", **go)], None, None, None, "distance=0", "drift=4")
        self.assertEqual([[[round(x, 3) for x in s[5]] for s in f[t]["sprites"]] for t in (0.05, 0.5, 1.0)], [[[0, 0.1, 0.2]] * 2, [[0, 0, 2]] * 2, [[0, 0, 4]] * 2])
        f = self.frames([self.part(_fxAttachTo="NOTHING", **go)], None, None, None, "distance=0", "drift=4")
        self.assertLess(self.place(f[1.0])[2], 2.01)                                                            # hangs on nothing: it runs after it

    def test_a_short_arc_shows_what_is_bright_in_its_middle(self):
        # its points stand farther apart than it is long: with the two ends alone nothing of it would be seen. The 0.25 is no length: it does not begin again
        zap = item("z", _fxTextureName="art/fx/texture/arc", _fxAttachTo="CASTER", _fxTargetName="TARGET", _fxCPointSpacing="4", _fxTessellationDist="4",
                   _fxLightningLengthColor="[0:#0,0,0,1:L][0.63:#1,1,1,1:L][0.744:#1,1,1,1:L][1:#0,0,0,1:L]L;.25")
        points = self.frames([], {"_fxLightningList": [zap]})[0.2]["strips"][0][-1]
        self.assertEqual((points[0][5], points[-1][5]), (0, 0))
        self.assertEqual(max(p[5] for p in points), 1)

    def test_facing(self):
        f = self.frames([self.part(_fxAttachTo="TARGET", _fxFacing="true", _fxTargetName="CASTER")], None, None, dict(OrientationAxis="NONE"))
        s, = f[0.5]["sprites"]
        self.assertEqual(([round(x, 3) for x in s[6]], [round(x, 3) for x in s[7]]), ([-1, 0, 0], [0, 1, 0]))

    def test_facing_does_nothing_when_he_is_his_own_target(self):
        # the lights that circle around somebody who heals himself hang on a part at his feet that faces the target's chest: they would tip over
        part = self.part(_fxFacing="true", _fxTargetName="TARGET", _fxTargetBoneName="top")
        turn = lambda *args: [[round(x, 3) for x in v] for v in self.frames([part], None, None, dict(OrientationAxis="NONE"), "bone=top:0,2,0", *args)[0.5]["sprites"][0][6:8]]
        self.assertEqual(turn("distance=0"), [[1, 0, 0], [0, 1, 0]])
        self.assertEqual(turn(), [[1, 0, 0], [0, 0.707, -0.707]])                                                 # somebody else: up to his chest

    def turning(self, *args, kind="DUMMY_EMITTER", at="(0.1,0,0)", part=None, lists=None, emit=None, **fields):
        """A part with these fields carries an emitter at a distance: where its particle is over the time."""
        self.more = {"turner": dict({"ParticleType": kind, "LifeSpan": "0"}, **fields)}
        self.addCleanup(self.__dict__.pop, "more", None)
        f = self.frames([item("d", _fxResourceName="/art/fx/particles/turner.prt", **(part or {"_fxAttachTo": "CASTER"})), self.part(_fxAttachTo="d", _fxAttachPosition=at)], lists, emit, None, *args)
        return {t: x["sprites"][0] for t, x in f.items() if x["sprites"]}

    def near(self, sprite, at, delta=0.0005):
        for a, b in zip(sprite[5], at):
            self.assertAlmostEqual(a, b, delta=delta, msg=f"{sprite[5]} {at}")

    def test_a_part_that_spins_carries_others_round(self):
        # half a turn in a second; an emitter that emits nothing does the same
        for kind in ("DUMMY_EMITTER", "BASIC_EMITTER"):
            for step in ("step=0.05", "step=0.01", "step=0.1"):
                f = self.turning(step, kind=kind, DeltaRotation3D="(0,3.14159265,0)")
                self.near(f[0.5], (0, 0, -0.1))
                self.near(f[1.0], (-0.1, 0, 0))

    def test_a_part_that_is_turned_at_its_start(self):
        # degrees; the emitter is turned along, so it throws its particles in that direction
        f = self.turning(InitialRotation3D="(0,90,0)", emit=dict(STILL, LinkChildren="false"))
        self.near(f[0.05], (0, 0, -0.1))
        self.near(f[1.0], (0, 0, -0.1))
        self.assertEqual([round(x, 3) for x in f[1.0][6]], [0, 0, -1])
        f = self.turning(InitialRotation3D="(0,<-180,180,360,0>,0)")                                    # at random, but once for all its life
        self.assertAlmostEqual(math.hypot(f[0.5][5][0], f[0.5][5][2]), 0.1, delta=0.0005)
        self.assertNotAlmostEqual(f[0.5][5][0], 0.1, delta=0.001)
        self.assertEqual(f[0.05][5], f[1.0][5])

    def test_spin_about_its_own_axes_or_about_those_of_its_place(self):
        # turned by 90 degrees about x its own y axis lies along z
        both = dict(InitialRotation3D="(90,0,0)", DeltaRotation3D="(0,1.57079633,0)")
        self.near(self.turning(at="(0,0.1,0)", **both)[1.0], (0.1, 0, 0))                               # first along z, then carried round y
        self.near(self.turning(at="(0,0.1,0)", DeltaRotationUseLocalSpace="true", **both)[1.0], (0, 0, 0.1))        # it lies on its own axis and stays
        # its place in the effect is turned as well, and the spin goes about those axes: a barrel turns about its own length
        f = self.turning(at="(0,0.1,0)", DeltaRotation3D="(0,1.57079633,0)", part=dict(_fxAttachTo="CASTER", _fxAttachRotation="(90,0,0)"))
        self.near(f[1.0], (0, 0, 0.1))

    def test_a_spin_that_changes(self):
        # from nothing to a half turn a second over one second: a quarter turn in all, at every frame rate
        for step in ("step=0.05", "step=0.01", "step=0.1"):
            f = self.turning(step, DeltaRotation3D="[0:(0,0,0):L][1:(0,3.14159265,0):L]O;1")
            self.near(f[1.0], (0, 0, -0.1), 0.001)
            self.near(f[0.5], (0.1 * math.cos(math.pi / 8), 0, -0.1 * math.sin(math.pi / 8)), 0.001)

    def test_what_an_emitter_turns_at_birth_are_its_particles(self):
        # it throws them along the same way; only its spin turns the part itself
        throw = dict(LinkChildren="false", EmitFrequency="999")
        for more in (dict(), dict(InitialRotation3D="(0,90,0)")):
            s, = self.frames([self.part()], None, dict(throw, **more), dict(Trajectory="(1,0,0)"))[1.0]["sprites"]
            self.near(s, (1, 0, 0), 0.005)
        f = self.frames([self.part()], None, dict(LinkChildren="true", EmitFrequency="999", DeltaRotation3D="(0,1.57079633,0)"), dict(Trajectory="(1,0,0)"))
        self.near(f[1.0]["sprites"][0], (0, 0, -1), 0.005)

    def test_a_part_that_is_let_go_is_not_turned_twice(self):
        # an eighth of a turn in 0.5 s, then it is let go and goes on turning from there
        go = {"_fxAttacherList": [item("a", sdelay="0:00:00.500", _fxAttachThis="d", _fxAttachTo="NOTHING")]}
        f = self.turning(DeltaRotation3D="(0,1.57079633,0)", lists=go)
        for t in (0.45, 0.5, 0.55, 1.0):
            a = math.pi / 2 * t
            self.near(f[t], (0.1 * math.cos(a), 0, -0.1 * math.sin(a)))

    def test_a_mover_meets_a_part_that_is_carried_round(self):
        # its way does not depend on the frame rate: the target is looked at 60 times a second
        self.more = {"turner": dict(ParticleType="DUMMY_EMITTER", DeltaRotation3D="(0,3,0)")}
        self.addCleanup(self.__dict__.pop, "more", None)
        parts = [item("d", _fxResourceName="/art/fx/particles/turner.prt", _fxAttachTo="CASTER"), item("goal", _fxResourceName=DUMMY, _fxAttachTo="d", _fxAttachPosition="(0,0,1)"),
                 self.part("go", _fxAttachTo="NOTHING", _fxStartLoc="CASTER", _fxTargetName="goal", _fxSpeed="2", _fxTolerance="0.02")]
        at = [self.frames(parts, None, None, None, step)[0.4]["sprites"][0][5] for step in ("step=0.1", "step=0.05", "step=0.01")]
        for x in at[:2]:
            np.testing.assert_allclose(x, at[2], atol=0.04)                                             # (the target covers 0.05 in that time)
        # also in its very first step, when nothing has turned yet
        np.testing.assert_allclose(self.frames(parts, None, None, None, "step=0.4")[0.4]["sprites"][0][5], at[2], atol=0.04)

    def carrying(self, kid, parent=None, part=None, *args):
        """A particle that is not seen itself carries an emitter: the sprites of that emitter over the time."""
        self.more = {"kid": {**EMIT, "EmitSpec": "/art/fx/particles/seen.prt", **kid}, "seen": {**BIT, "LifeSpan": "9"}}
        self.addCleanup(self.__dict__.pop, "more", None)
        parent = {"DoChildEmitter": "true", "EmitSpec": "/art/fx/particles/kid.prt", "LifeSpan": "0.5", "DiffuseColor": "#0,0,0,0", "Trajectory": "(1,0,0)", **(parent or {})}
        f = self.frames([self.part(**(part or {}))], None, dict(EmitFrequency="999", LinkChildren="false"), parent, *args)
        return {t: sorted(round(s[5][0], 3) for s in x["sprites"]) for t, x in f.items()}

    def test_a_particle_carries_an_emitter(self):
        # it leaves its particles along the way, and it ends with the particle that carries it
        for step in ("step=0.05", "step=0.1", "step=0.01"):
            f = self.carrying(dict(LinkChildren="false"), None, None, step)
            np.testing.assert_allclose(f[0.4], [0, 0.1, 0.2, 0.3, 0.4], atol=0.012, err_msg=step)
            np.testing.assert_allclose(f[1.0], [0, 0.1, 0.2, 0.3, 0.4, 0.5], atol=0.012, err_msg=step)
        self.assertEqual(self.carrying(dict(LinkChildren="true"))[0.4], [0.4] * 5)                               # they go along
        for more in (dict(DoChildEmitter="false"), dict(EmitSpec="")):
            self.assertEqual(self.carrying({}, more)[0.4], [])
        self.assertEqual(self.carrying(dict(LifeSpan="0.15"))[1.0], [0, 0.1])                                    # an emitter with a life of its own ends by that

    def test_a_carrier_from_the_run_up(self):
        # its emitter has a second behind it when the effect begins, and it leaves its particles along that way too
        self.more = {"kid": {**EMIT, "EmitSpec": "/art/fx/particles/seen.prt"}, "seen": {**BIT, "LifeSpan": "9"}}
        self.addCleanup(self.__dict__.pop, "more", None)
        carrier = dict(LifeSpan="1", Trajectory="(1,0,0)", DoChildEmitter="true", EmitSpec="/art/fx/particles/kid.prt", DiffuseColor="#0,0,0,0")
        for step in ("step=0.05", "step=0.02"):
            f = self.frames([self.part()], None, dict(EmitFrequency="0.5", RunUp="true"), carrier, step)
            first = sorted(s[5][0] for s in f[float(step[5:])]["sprites"])                                       # born at -1, -0.5 and 0
            np.testing.assert_allclose(first, sorted([k / 10 for k in range(11)] + [k / 10 for k in range(6)] + [0]), atol=0.021, err_msg=step)
            every = [s[5][0] for s in f[1.0]["sprites"]]
            self.assertTrue(-0.001 <= min(every) and max(every) <= 1.001, (step, min(every), max(every)))

    def test_what_a_particle_carries_turns_too(self):
        # an emitter that spins does so as well when a particle takes it along or an emitter emitted it
        throw = dict(LinkChildren="true", EmitFrequency="999", EmitSpec="/art/fx/particles/seen.prt", LifeSpan="9", DeltaRotation3D="(0,1.57079633,0)")
        self.more = {"kid": {**EMIT, **throw}, "seen": {**BIT, "LifeSpan": "9", "Trajectory": "(1,0,0)"}}
        self.addCleanup(self.__dict__.pop, "more", None)
        kid = "/art/fx/particles/kid.prt"
        for how in (dict(LifeSpan="9", DoChildEmitter="true", EmitSpec=kid, DiffuseColor="#0,0,0,0"), self.more["kid"]):
            f = self.frames([self.part()], None, dict(EmitFrequency="999"), how)
            self.near(f[1.0]["sprites"][0], (0, 0, -1), 0.005)

    def test_motion_is_a_speed(self):
        # "falling dust" has nothing else that would let it fall. Drag does not take it, and one that looks where it flies turns with it
        for linked in ("true", "false"):
            for more, place in ((dict(Motion="(0,-0.5,0)"), (0, -0.5, 0)), (dict(Motion="(0,-0.5,0)", Drag="1"), (0, -0.5, 0)),
                                (dict(Motion="(0,-0.5,0)", Trajectory="(1,0,0)"), (1, -0.5, 0)),
                                (dict(Motion="[0:(0,0,0):L][1:(1,0,0):L]O"), (0.5, 0, 0)),
                                (dict(Motion="[0:(1,0,0):L][0.5:(1,0,0):I][0.5:(-1,0,0):L][1:(-1,0,0):L]O"), (0, 0, 0))):
                f = self.frames([self.part()], None, dict(EmitFrequency="999", LinkChildren=linked), dict(LifeSpan="1.001", **more))
                np.testing.assert_allclose(f[1.0]["sprites"][0][5], place, atol=0.04, err_msg=str((linked, more)))
                self.assertLess(max(math.dist(f[a]["sprites"][0][5], f[b]["sprites"][0][5]) for a, b in ((0.25, 0.3), (0.5, 0.55), (0.75, 0.8))), 0.06)
        f = self.frames([self.part()], None, dict(EmitFrequency="999"), dict(LifeSpan="9", Motion="(1,0,0)", AlignToTrajectory="true"))
        g = self.frames([self.part()], None, dict(EmitFrequency="999"), dict(LifeSpan="9", Trajectory="(1,0,0)", AlignToTrajectory="true"))
        self.assertEqual(f[0.5]["sprites"], g[0.5]["sprites"])

    def test_the_motion_of_a_particle_moves_all_of_it(self):
        # a circle on top of its way: its ribbon's head and what it carries are where the particle is seen
        self.more = {"kid": {**EMIT, "LinkChildren": "true", "EmitSpec": "/art/fx/particles/seen.prt"}, "seen": {**BIT, "LifeSpan": "0.11", "Size2D": "3"}}
        self.addCleanup(self.__dict__.pop, "more", None)
        ring = "[0:(0.2,0,0):L][0.25:(0,0.2,0):L][0.5:(-0.2,0,0):L][0.75:(0,-0.2,0):L][1:(0.2,0,0):L]P;0.4"
        bit = {**RIBBON, "LifeSpan": "9", "TrailDecay": "0.3", "Motion": ring, "Trajectory": "(0,0,0.5)", "DoChildEmitter": "true", "EmitSpec": "/art/fx/particles/kid.prt"}
        seen = set()
        for linked in ("true", "false"):
            f = self.frames([self.part(_fxAttachRotation="(0,0,30)", _fxAttachPosition="(1,0,0)")], None, dict(EmitFrequency="999", LinkChildren=linked), bit)
            for t in (0.0, 0.05, 0.3, 0.55, 1.0)[1:]:
                own, = [s[5] for s in f[t]["sprites"] if abs(s[9] - 2) < 0.001 or abs(s[10] - 2) < 0.001]
                kid = [s[5] for s in f[t]["sprites"] if abs(s[10] - 6) < 0.001]
                (_, _, points), = f[t]["ribbons"]
                np.testing.assert_allclose([(points[0][i] + points[0][i + 3]) / 2 for i in range(3)], own, atol=1e-4)
                self.assertTrue(kid)
                np.testing.assert_allclose(kid, [own] * len(kid), atol=1e-4)
                self.assertLess(math.hypot(own[0] - 1, own[1]), 0.05)                                       # 0.2 per second, round in 0.4 s
                seen.add(tuple(round(x, 3) for x in own[:2]))
            wide = [(p[0] + p[3]) / 2 for p in points]
            self.assertGreater(max(wide) - min(wide), 0.01)                                                      # the ribbon goes round as well
        self.assertGreater(len(seen), 3)

    def test_the_target_of_an_effect_that_a_particle_starts(self):
        # four particles lie apart and each starts an effect. What hangs on its target is at the particle as well, unless something in the
        # effect goes from the caster to the target; the target of the outer effect is at (0,0,2)
        hang = lambda name, on, **kw: item(name, _fxResourceName="/art/fx/particles/look.prt", _fxAttachTo=on, **kw)
        dummy = item("d", _fxResourceName=DUMMY, _fxAttachTo="TARGET", _fxAttachPosition="(0,1,0)")
        fly = dict(_fxStartLoc="CASTER", _fxSpeed="9", _fxTolerance="0")
        arc = "<f name='_fxLightningList'><e>" + item("z", _fxAttachTo="CASTER", _fxTargetName="d", _fxTextureName="art/fx/texture/arc") + "</e></f>"
        def places(inner, top=""):
            self.more = {"seen": {**BIT, "LifeSpan": "9"}, "look": {**EMIT, **STILL, "EmitSpec": "/art/fx/particles/seen.prt"}, "in": effect(emitters=inner, top=top)}
            f = self.frames([self.part()], None, dict(EmitFrequency="999", NumberToEmit="4", EmitterShape="Box", BoxSize="(1,0,1)"),
                            dict(ParticleType="FXSPEC", EmitFXSpec="/art/fx/fxspec/in.fxspec", LifeSpan="9"), "seconds=0.55")[0.5]
            return sorted(tuple(round(x, 3) for x in s[5]) for s in f["sprites"])
        self.addCleanup(self.__dict__.pop, "more", None)
        at = places([hang("c", "CASTER")])
        self.assertEqual(len(set(at)), 4)
        self.assertTrue(all(abs(p[0]) <= 0.5 and abs(p[2]) <= 0.5 for p in at))
        self.assertEqual(places([hang("t", "TARGET")]), at)
        self.assertEqual(places([hang("c", "CASTER"), hang("t", "TARGET")]), sorted(at * 2))
        # an arc between two parts that both hang on the target does not reach from one to the other, whatever its unused fields say
        self.assertEqual(places([hang("t", "TARGET"), dummy, item("b", _fxResourceName=DUMMY, _fxAttachTo="TARGET")], arc.replace("CASTER", "b")), at)
        self.assertEqual(places([hang("t", "TARGET")] + [hang("m", "NOTHING", _fxTargetName="TARGET", **fly)]), [(0, 0, 2)] * 8)
        self.assertEqual(places([hang("t", "TARGET"), dummy], arc), [(0, 0, 2)] * 4)                              # over what it aims at
        self.assertEqual(places([dummy, hang("m", "NOTHING", _fxTargetName="d", **fly)]), [(0, 1, 2)] * 4)

    def test_an_effect_goes_with_the_particle_that_started_it(self):
        self.addCleanup(self.__dict__.pop, "more", None)
        self.more = {"seen": {**BIT, "LifeSpan": "9"}, "look": {**EMIT, **STILL, "EmitSpec": "/art/fx/particles/seen.prt"},
                     "in": effect(emitters=[item("c", _fxResourceName="/art/fx/particles/look.prt", _fxAttachTo="CASTER", _fxAttachPosition="(1,0,0)")])}
        part = {"_fxTransformerList": [self.change(_trIgnorePosition="false", _trTargetPosition="(0,0,4)", _trIgnoreRotation="false", _trTargetRotation="(0,90,0)")]}
        start = dict(ParticleType="FXSPEC", EmitFXSpec="/art/fx/fxspec/in.fxspec", LifeSpan="0.5")
        def places(emit, lists=part, **kw):
            f = self.frames([self.part(**kw)], lists, dict(EmitFrequency="999", **emit), start)
            return [self.place(f[t]) for t in (0.2, 0.4, 1.0)]
        # where the file links the particle it goes along with its part and turns with it, else it stays where it was born
        self.assertEqual(places(dict(LinkChildren="true")), [[0.707, 0, 1.293], [0, 0, 3], [0, 0, 3]])
        self.assertEqual(places(dict(LinkChildren="false")), [[1, 0, 0]] * 3)
        # it flies as fast as other particles, for half a second
        fly = dict(EmitterShape="Spray", SprayAngle="0", InitialParticleVelocity="(0,0,2)")
        self.assertEqual(places(dict(LinkChildren="false", **fly), None), [[1, 0, 0.4], [1, 0, 0.8], [1, 0, 1]])
        self.assertEqual(places(dict(LinkChildren="true", **fly), None, _fxAttachRotation="(0,90,0)"), [[0.4, 0, -1], [0.8, 0, -1], [1, 0, -1]])
        # the emitter is over long before the effect that it started
        self.assertEqual(places(dict(LinkChildren="true", LifeSpan="0.1"))[1], [0, 0, 3])

    def test_the_turn_of_a_part_without_an_attachment(self):
        # it flies along the z axis of its emitter, which -90 degrees about x turns up
        fly = dict(EmitFrequency="999", EmitterShape="Spray", SprayAngle="0", InitialParticleVelocity="(0,0,2)")
        def place(**kw):
            return self.place(self.frames([self.part(**kw)], None, fly)[0.5])
        loose = dict(_fxAttachTo="NOTHING", _fxStartLoc="CASTER")
        ahead, up, down, left = [0, 0, 1], [0, 1, 0], [0, -1, 0], [1, 0, 0]
        for kw, want in ((loose, ahead), (dict(loose, _fxRotation="(-90,0,0)"), up), (dict(loose, _fxAttachRotation="(-90,0,0)"), up),
                         (dict(loose, _fxRotation="(-90,0,0)", _fxAttachRotation="(-90,0,0)"), up), (dict(loose, _fxRotation="(-90,0,0)", _fxAttachRotation="(90,0,0)"), up),
                         (dict(_fxRotation="(-90,0,0)"), ahead), (dict(_fxRotation="(-90,0,0)", _fxAttachRotation="(90,0,0)"), down), (dict(_fxAttachRotation="(0,90,0)"), left)):
            self.assertEqual([x + 0 for x in place(**kw)], want, kw)

    def test_no_more_than_once_an_update(self):
        # a frequency shorter than the time between two updates counts as that time
        for rate, n in (("HIGH", 60), ("NORMAL", 30), ("LOWNORMAL", 20), ("LOW", 10)):
            for gap in ("0", "0.001"):
                s = self.frames([self.part()], None, dict(EmitFrequency=gap, UpdateRate=rate), dict(LifeSpan="9"), "step=0.05")[1.0]["sprites"]
                self.assertAlmostEqual(len(s), n + 1, delta=1, msg=(rate, gap))

    def test_directions_between_two_frames(self):
        # one turn in a second and fifty particles: fifty directions at every frame rate, not one a frame
        throw = dict(EmitFrequency="0.02", UpdateRate="HIGH", DeltaRotation3D="(0,6.28318531,0)")
        for step in ("step=0.1", "step=0.05", "step=0.01"):
            s = self.frames([self.part()], None, throw, dict(Trajectory="(1,0,0)"), step)[1.0]["sprites"]
            self.assertEqual(len(s), 51)
            for x in s:                                                                                         # one that has flown for t was thrown at 1 - t
                far = math.hypot(x[5][0], x[5][2])
                off = (math.degrees(math.atan2(-x[5][2], x[5][0])) - 360 * (1 - far) + 180) % 360 - 180
                if far > 0.02:
                    self.assertLess(abs(off), 2, (step, far))

    def test_a_part_that_starts_again(self):
        # a clock starts the dummy every 0.4 s: it turns from the beginning again, and at random by another angle each time
        self.addCleanup(self.__dict__.pop, "more", None)
        clock = item("clock", _fxTimerType="TICKER", _fxFireRate="0:00:00.400")
        dummy = item("d", start="ONFXTICK", of="clock", sof="clock", _fxResourceName="/art/fx/particles/turner.prt", _fxAttachTo="CASTER")
        def angles(**turner):
            self.more = {"turner": dict(ParticleType="DUMMY_EMITTER", **turner)}
            f = self.frames([dummy, self.part(sdelay="0:00:00.400", _fxAttachTo="d", _fxAttachPosition="(1,0,0)")], {"_fxList": [clock]}, None, None, "step=0.1", "seconds=1.7")
            return {t: math.degrees(math.atan2(-x["sprites"][0][5][2], x["sprites"][0][5][0])) for t, x in f.items() if x["sprites"]}
        for spin, at in (("(0,1,0)", lambda t: t), ("[0:(0,0,0):L][1:(0,1,0):L]O;1", lambda t: t * t / 2)):
            a = angles(DeltaRotation3D=spin)
            for t in (0.5, 0.7, 0.9, 1.1, 1.3, 1.5):
                self.assertAlmostEqual(a[t], math.degrees(at((t + 1e-6) % 0.4)), delta=0.1, msg=(spin, t))
        a = angles(InitialRotation3D="(0,<-180,180,360,0>,0)")
        self.assertEqual([round(a[t] - a[u], 2) for t, u in ((0.5, 0.7), (0.9, 1.1), (1.3, 1.5))], [0, 0, 0])
        self.assertEqual(len({round(a[t]) for t in (0.5, 0.9, 1.3)}), 3)

    def test_what_is_handed_on(self):
        # the part's _fxTrailDecayModifier reaches the ribbons of emitters that began with its particles, both ways
        self.addCleanup(self.__dict__.pop, "more", None)
        ribbon = {**BIT, **RIBBON, "TrailDecay": "0.2", "LifeSpan": "9", "Trajectory": "(1,0,0)"}
        for how in (dict(ParticleType="BASIC_EMITTER", LifeSpan="5", EmitFrequency="999", NumberToEmit="1", MaxActiveEmissions="9", EmitSpec="/art/fx/particles/long.prt"),
                    dict(LifeSpan="9", DoChildEmitter="true", EmitSpec="/art/fx/particles/kid.prt", DiffuseColor="#0,0,0,0")):
            self.more = {"long": ribbon, "kid": {**EMIT, "EmitFrequency": "999", "EmitSpec": "/art/fx/particles/long.prt"}}
            for more, want in (("1", 0.2), ("2", 0.4), ("0.5", 0.1)):
                (_, _, p), = self.frames([self.part(_fxTrailDecayModifier=more)], None, dict(EmitFrequency="999"), how)[1.0]["ribbons"]
                self.assertAlmostEqual(p[0][0] - p[-1][0], want, delta=0.025, msg=(how["ParticleType"] if "ParticleType" in how else "carried", more))
        # and the weapon's colour reaches an effect that a particle starts
        self.more = {"seen": {**BIT, "LifeSpan": "9", "DiffuseColor": "#0.1,0.2,0.5,1", "UseWeaponColor": "true", "WeaponColor_Red": "#1,0,0,1"},
                     "look": {**EMIT, "EmitFrequency": "999", "EmitSpec": "/art/fx/particles/seen.prt"},
                     "in": effect(emitters=[item("e", _fxResourceName="/art/fx/particles/look.prt", _fxAttachTo="CASTER")])}
        for args, want in (((), [0.1, 0.2, 0.5, 1]), (("WEAPONCOLOR=RED",), [0.5, 0, 0, 1])):
            s, = self.frames([self.part()], None, dict(EmitFrequency="999"), dict(ParticleType="FXSPEC", EmitFXSpec="/art/fx/fxspec/in.fxspec", LifeSpan="5"), *args)[0.5]["sprites"]
            np.testing.assert_allclose(s[14], want, atol=1e-6)

    def test_what_a_particle_carries_ends_with_its_part(self):
        # a particle outlives its part, and so does what it carries; HIDE takes all of it away
        for how, left in (("NORMAL", 7), ("HIDE", 0)):
            f = self.carrying({}, dict(LifeSpan="0.6"), dict(_fxHowToStop=how), "stop=0.25", "step=0.05")
            self.assertEqual((len(f[0.25]), len(f.get(1.0, []))), (3, left), how)
        # the part names the particle itself: it stays as long as the part runs
        f = self.carrying({}, dict(LifeSpan="0.1"), dict(_fxResourceName="/art/fx/particles/bit.prt"), "stop=0.35", "step=0.05")
        self.assertEqual(len(f[1.0]), 4)

    def test_an_emitter_that_carries_itself(self):
        # one a level and five levels, or as many as there is room for
        self.more = {"seen": {**BIT, "LifeSpan": "9", "DoChildEmitter": "true", "EmitSpec": "/art/fx/particles/kid.prt"}, "kid": {**EMIT, "EmitSpec": "/art/fx/particles/seen.prt", "EmitFrequency": "999"}}
        self.addCleanup(self.__dict__.pop, "more", None)
        self.assertEqual(len(self.frames([self.part(_fxResourceName="/art/fx/particles/kid.prt")])[1.0]["sprites"]), 5)
        self.more["kid"].update(EmitFrequency="0.01", NumberToEmit="20")
        most = max(len(f["sprites"]) for f in self.frames([self.part(_fxResourceName="/art/fx/particles/kid.prt")]).values())
        self.assertGreater(most, 1000)
        self.assertLessEqual(most, 4096)

    def test_model_fades(self):
        m = item("m", _fxResourceName=r"\art\x.gr2", _fxAttachTo="CASTER", _fxAttachPosition="(0,1,0)", _fxScale="(1,2,3)", _fxHowToStartModel="FADE_IN", _fxFadeInTime="0:00:00.200",
                 _fxHowToStopModel="FADE_OUT", _fxFadeOutTime="0:00:00.400")
        f = self.frames([], {"_fxModelList": [m]}, None, None, "stop=0.5")
        a = {t: [round(x[7][3], 3) for x in f[t]["meshes"]] for t in f}
        self.assertEqual([a.get(t) for t in (0.1, 0.4, 0.6, 0.7)], [[0.5], [1], [0.75], [0.5]])
        self.assertFalse(a.get(0.95))
        n, _, at, *_, scale, _, _ = f[0.4]["meshes"][0]
        self.assertEqual((n, at, scale), ("%016x" % tor.key("/art/x.gr2"), [0, 1, 0], [1, 2, 3]))
        f = self.frames([], {"_fxModelList": [item("m", _fxResourceName="/art/x.gr2", _fxAttachTo="CASTER")], "_fxModelFaderList": [item("f", _fxAssetName="m", _mfDuration="0:00:00.400")]})
        self.assertEqual([[round(x[7][3], 3) for x in f[t]["meshes"]] for t in (0.1, 0.3, 0.8)], [[0.75], [0.25], []])

    def test_a_model_as_a_particle(self):
        # its tint, and whether it is added to what is behind it
        for color, want in (("#0,0,0,0.5", [1, 1, 1, 0.5]), ("[0:#0,0,0,0:L][1:#0,0,0,1:L]O", [1, 1, 1, 0.5]), ("#0.5,0.25,0,1", [0.5, 0.25, 0, 1]), ("[0:#0,0,0,1:L][1:#1,0,0,1:L]O", [0.5, 0, 0, 1])):
            f = self.frames([self.part()], None, dict(EmitFrequency="999"), dict(ParticleType="GRANNY", GrannyFileName="/art/x.gr2", LifeSpan="1", DiffuseColor=color), "step=0.05")
            np.testing.assert_allclose(f[0.5]["meshes"][0][7], want, atol=0.06, err_msg=color)
        for src, dst, want in (("SRCALPHA", "ONE", 1), ("ONE", "ONE", 1), ("SRCALPHA", "INVSRCALPHA", 0), ("SRCALPHA", "ZERO", 0), ("ZERO", "ONE", 0), ("SRCCOLOR", "ONE", 0)):
            f = self.frames([self.part()], None, dict(EmitFrequency="999"), dict(ParticleType="GRANNY", GrannyFileName="/art/x.gr2", LifeSpan="1", SourceBlend="D3DBLEND_" + src, DestBlend="D3DBLEND_" + dst))
            self.assertEqual(f[0.5]["meshes"][0][8], want, (src, dst))
        f = self.frames([self.part()], None, dict(EmitFrequency="999"), dict(ParticleType="GRANNY", GrannyFileName="/art/x.gr2", LifeSpan="1", SourceBlend="", DestBlend=""))
        self.assertEqual(f[0.5]["meshes"][0][8], 0)                                            # not a word about it: as its material says

    def test_the_way_out_of_a_point(self):
        # on from the middle: a flat radius keeps them flat, a line on its line, and without a radius they go all ways
        many = dict(EmitFrequency="999", NumberToEmit="60", InitialParticleVelocity="0.5")
        for shape, name in (("Point", "EmitterRadius"), ("Ellipsoid", "EllipsoidRadii")):
            for radius, still in (("(0.4,0,0.2)", (1,)), ("(0,0,0.3)", (0, 1)), ("(0,0,0)", ())):
                f = self.frames([self.part()], None, dict(many, EmitterShape=shape, **{name: radius}), dict(LifeSpan="9"), "step=0.5")
                a, b = (np.array([s[5] for s in f[t]["sprites"]]) for t in (0.5, 1.0))
                move = b - a
                np.testing.assert_allclose(np.linalg.norm(move, axis=1), 0.25, atol=0.002, err_msg=radius)
                np.testing.assert_allclose(np.cross(a, move), 0, atol=0.002, err_msg=radius)                    # straight away from the middle
                for i in range(3):
                    (self.assertLess if i in still else self.assertGreater)(np.abs(move[:, i]).max(), 0.001 if i in still else 0.1, (shape, radius, i))
        # and inwards with a negative speed: a ring closes
        f = self.frames([self.part()], None, dict(many, EmitterRadius="(1,0,1)", InitialParticleVelocity="-0.2"), dict(LifeSpan="9"), "step=0.5")
        a, b = (np.linalg.norm([s[5] for s in f[t]["sprites"]], axis=1) for t in (0.5, 1.0))
        np.testing.assert_allclose(np.where(a > 0.1, a - b, 0.1), 0.1, atol=0.002)

    def test_what_points_where_it_flies(self):
        # y ahead and -z up, for a model and for a picture that does not turn to the camera; x stays when it flies straight up
        rock = dict(ParticleType="GRANNY", GrannyFileName="/art/x.gr2", LifeSpan="9", AlignToTrajectory="true")
        rise = 0.5 ** 0.5
        for fly, want in (("(0,0,2)", ((1, 0, 0), (0, 0, 1), (0, -1, 0))), ("(0,0,-2)", ((-1, 0, 0), (0, 0, -1), (0, -1, 0))), ("(3,0,0)", ((0, 0, -1), (1, 0, 0), (0, -1, 0))),
                          ("(0,0.1,0)", ((1, 0, 0), (0, 1, 0), (0, 0, 1))), ("(0,-1,0)", ((1, 0, 0), (0, -1, 0), (0, 0, -1))), ("(0,1,1)", ((1, 0, 0), (0, rise, rise), (0, -rise, rise)))):
            for linked in ("true", "false"):
                emit = dict(EmitFrequency="999", LinkChildren=linked)
                (m,) = self.frames([self.part()], None, emit, dict(rock, Trajectory=fly))[0.5]["meshes"]
                np.testing.assert_allclose(m[3:6], want, atol=0.002, err_msg=fly + linked)
                (m,) = self.frames([self.part()], None, emit, dict(rock, Trajectory=fly, AlignToTrajectory="false"))[0.5]["meshes"]
                np.testing.assert_allclose(m[3:6], np.eye(3), atol=0.002, err_msg=fly + linked)
        # its own turn comes first, so it spins about its flight; a changing way counts as well; a scale stays with the axes of the emitter
        (m,) = self.frames([self.part()], None, dict(EmitFrequency="999", LinkChildren="true"), dict(rock, Trajectory="(0,0,2)", InitialRotation3D="(0,90,0)"))[0.5]["meshes"]
        np.testing.assert_allclose(m[4], (0, 0, 1), atol=0.002)
        self.assertAlmostEqual(abs(m[3][1]), 1, places=2)
        for fly, y, size in (("[0:(0,0,1):L][1:(0,0,3):L]O", (0, 0, 1), (1, 3, 2)), ("[0:(1,0,0):L][1:(3,0,0):L]O", (1, 0, 0), (3, 1, 2)), ("(3,0,0)", (1, 0, 0), (3, 1, 2))):
            for linked in ("true", "false"):
                f = self.frames([self.part(_fxScale="(1,2,3)")], None, dict(EmitFrequency="999", LinkChildren=linked), dict(rock, Trajectory=fly))
                for t in (0.05, 0.5):
                    np.testing.assert_allclose(f[t]["meshes"][0][4], y, atol=0.002, err_msg=fly)
                    np.testing.assert_allclose(f[t]["meshes"][0][6], size, atol=0.01, err_msg=fly)

    def test_what_a_lower_quality_leaves_alone(self):
        # models, effects and what invisible particles carry come in full, also when sprites have taken all their places
        seen = {**BIT, "LifeSpan": "9"}
        rock = {**seen, "ParticleType": "GRANNY", "GrannyFileName": "/art/x.gr2"}
        emits = lambda what, gap="0.05": {**EMIT, "EmitSpec": f"/art/fx/particles/{what}.prt", "EmitFrequency": gap, "LinkChildren": "true"}
        inner = effect(top="<f name='_fxModelList'><e>" + item("m", _fxResourceName="/art/x.gr2", _fxAttachTo="CASTER") + "</e></f>")
        for name, more in (("models", {"cue": emits("rock")}),
                           ("effects", {"cue": emits("starts"), "starts": {"ParticleType": "FXSPEC", "EmitFXSpec": "/art/fx/fxspec/inner.fxspec", "LifeSpan": "9"}, "inner": inner}),
                           ("carried models", {"cue": emits("carrier"), "carrier": {**seen, "DiffuseColor": "#0,0,0,0", "DoChildEmitter": "true", "EmitSpec": "/art/fx/particles/kid.prt"}, "kid": emits("rock", "999")})):
            self.more = {"rock": rock, **more}
            parts = [self.part(), self.part("cue", _fxResourceName="/art/fx/particles/cue.prt")]
            full, less = (self.frames(parts, None, dict(EmitFrequency="0.05", NumberToEmit="20", MaxActiveEmissions="1000"), None, *a)[0.9] for a in ((), ("share=0.5", "most=100")))
            self.assertGreater(len(full["sprites"]), 200, name)
            self.assertLessEqual(len(less["sprites"]), 100, name)
            self.assertGreater(len(full["meshes"]), 15, name)
            self.assertEqual(less["meshes"], full["meshes"], name)
        del self.more

    def test_quarters_of_a_sheet(self):
        # 1 top left, 2 bottom left, 4 top right, 8 bottom right; cells are counted row by row
        many = dict(STILL, NumberToEmit="60")
        for mask, cells in (("1", {0}), ("2", {2}), ("4", {1}), ("8", {3}), ("10", {2, 3}), ("15", {0, 1, 2, 3})):
            s = self.frames([self.part()], None, many, dict(TextureNumber=mask))[0.1]["sprites"]
            self.assertEqual(({x[15] for x in s}, {(x[3], x[4]) for x in s}), (cells, {(2, 2)}), mask)
        for size, cells in ((dict(), 1), (dict(TextureNumber="15", RowSize="8", ColumnSize="8"), 64)):             # the whole picture; a flipbook of its own
            s, = self.frames([self.part()], None, None, size)[0.1]["sprites"]
            self.assertEqual((s[3] * s[4], s[15]), (cells, 0))


SOFT = [dict(UseSoftParticles="true", SoftParticle_MaxDepth=a, SoftParticle_Sharpness=b)
        for a, b in (("0.02", "1"), ("", ""), ("0.00015", "0.58"), ("0.5", "x"), ("0.5", "0"), ("-1", "2"), ("0", "1"), ("0.5m", "0.01"))]


ERODE = [dict(TextureName2=r"\art\fx\texture\y.dds", AlphaTestReference=a, AlphaThresholdRange=r, **more) for a, r, more in (
    ("[0:0:L][1:1:L]O", "0.5", {}), ("0.1", "", {}), ("0.3", "x", dict(RowSize="8", ColumnSize="4")), ("0", "0.0305", dict(TextureNumber="3")), ("", "0.5", {}), ("0.5", "1", SOFT[0]))]


# smoke and dust get a short soft edge of our own: those with True
HAZE = [({"DestBlend": "D3DBLEND_INVSRCALPHA", "TextureName": "art\\fx\\texture\\" + name, **more}, on) for name, more, on in (
    ("smoke\\8x8_Smoke.dds", {}, True), ("debris\\2x2_fx_dirt_blast_bw.dds", {}, True), ("smoke\\bw_2x2_rocks.dds", {}, False),
    ("a\\dust.dds", dict(DestBlend="D3DBLEND_ONE"), False), ("a\\dust.dds", dict(OrientationAxis="NONE"), False), ("a\\dust.dds", dict(AlignToTrajectory="true"), False),
    ("a\\dust.dds", dict(UseSoftParticles="false"), True), ("a\\dust.dds", ERODE[0], False), ("a\\dust.dds", dict(SOFT[4]), False))]


# and glows that are wider than a man
WIDE = [(kw, on) for kw, on in (
    (dict(Size2D="0.4"), True), (dict(Size2D="0.39"), False), (dict(Size2D="[0:0.1:L][1:2.6:L]O;0.6"), True), (dict(Size2D="<0.1,0.5>"), True), (dict(Size2D="<0.5,0.1>"), True),
    (dict(Size2D="[0:<0.1,0.2>:L][1:0:L]O"), False), (dict(Size2D="2", OrientationAxis="Z"), False), (dict(Size2D="2", AlignToTrajectory="true"), False),
    (dict(Size2D="2", SourceBlend="D3DBLEND_ONE"), False), (dict(Size2D="2", DestBlend="D3DBLEND_INVSRCALPHA"), False), (dict(ERODE[0], Size2D="2"), False),
    (dict(SOFT[4], Size2D="2"), False), (dict(Size2D="2x"), False), (dict(Size2D=""), False))]


class Materials(unittest.TestCase):
    def test_the_clock_of_the_models(self):
        # the game clears its refdef and draws the effects before it writes the time into it: read there, every moving texture stands still
        source = (pathlib.Path(__file__).parents[3] / "codemp/client/cl_swtorfx.cpp").read_text(encoding="utf-8")
        self.assertNotIn("= rd->time", source)
        self.assertIn("seconds = theFxHelper.GetTime()", source)

    def test_names(self):
        p = prt.Prt(particle(BIT, UseParticleHueing="true", ParticleHueColors="[0:#0,0,0,1:L][1:#1,0,0,1:L]O"))
        m = pack.of_particle(p)
        self.assertEqual((m.texture, m.src, m.dst, m.glow), ("/art/fx/texture/x.dds", "SRCALPHA", "ONE", False))
        self.assertNotEqual(m.key, m._replace(glow=True).key)
        self.assertEqual(m.image, m._replace(glow=True).image)
        self.assertEqual("%016x" % tor.key("/art/fx/x.prt"), pack.text_key("/resources/art/fx/x.prt"))

    @unittest.skipUnless(TOOL, "SWFX_TOOL is not set")
    def test_same_names_in_the_core(self):
        cases = [("/a.prt", particle(BIT, **kw)) for kw in ({}, dict(UseParticleHueing="true", ParticleHueColors=" [0:#0,0,0,1:L][1:#1,0,0,1:L]O "),
                 dict(BloomMode="FULLBASE_MEDIUM", BackFace="false"), dict(DestBlend="D3DBLEND_INVSRCALPHA", TextureName="Art/FX/y.PSD"), dict(SourceBlend="D3DBLEND_ONE"), *SOFT, *ERODE, *(x for x, on in HAZE), *(x for x, on in WIDE), RIBBON,
                 dict(RIBBON, DestBlend="D3DBLEND_INVSRCALPHA"), dict(RIBBON, SourceBlend="D3DBLEND_ONE"), dict(RIBBON, SourceBlend="D3DBLEND_ZERO", DestBlend="D3DBLEND_ZERO"),
                 dict(RIBBON, TrailTexture="", BackFace="false", UseParticleHueing="true", ParticleHueColors="[0:#0,0,0,1:L][1:#1,0,0,1:L]O"), dict(RIBBON, TrailDecay="0"),
                 *(dict(RIBBON, TrailDecay=d) for d in ("<0.1,0.2,1,0>", "<-0.02,0.1,1,0.167>", "[0:1:L][1:0:L]O;1", "", "-1", "0.5x", "P(1)<1,2>")))]
        zap = f"<f name='_fxLightningList'><e>{item('z', _fxTextureName='art/fx/texture/arc', _fxUseTextureHueing='true', _fxTextureHueRamp='#1,0,0,1', _fxUseAlphaBlend='true')}</e></f>"
        cases.append(("/z.fxspec", effect(top=zap)))
        block = lambda b: struct.pack("<I", len(b)) + b
        r = subprocess.run([TOOL, "keys"], input=b"".join(block(n.encode()) + block(d) for n, d in cases), capture_output=True, timeout=20).stdout
        for name, d in cases:
            n = struct.unpack_from("<I", r)[0]
            got, r = r[4:4 + n].decode().split(), r[4 + n:]
            if name.endswith("prt"):
                p = prt.Prt(d)
                m, soft = pack.of_particle(p), pack.softness(p)
                want = [m and m.key, pack.soft_name(m, soft) if m and soft else None,
                        pack.erode_name(m, pack.erosion(p)) if m and pack.erosion(p) else None, getattr(pack.of_ribbon(p), "key", None)]
            else:
                want = [pack.of_zap(x).key for x in graph.build(FxSpec(d)).nodes if x.kind == "zap"]
            self.assertEqual(got, ["%016x" % tor.key(name)] + [x for x in want if x])
        self.assertEqual([pack.of_ribbon(prt.Prt(d)) is not None for n, d in cases[-8:-1]], [True, True, True, False, False, False, True])

    def test_dissolving(self):
        plain = pack.of_particle(prt.Prt(particle(BIT)))
        y = "/art/fx/texture/y.dds"
        self.assertEqual([pack.erosion(prt.Prt(particle(BIT, **x))) for x in ERODE], [(y, 500, 1, 1), (y, 0, 1, 1), (y, 0, 8, 4), (y, 31, 2, 2), None, None])
        text, name = pack.shader(plain, erode=(y, 500, 8, 4)), pack.text_key(y + "|")
        self.assertIn(f"\tcull\ttwosided\n\tq3map_nicErode swtorfx/t/{name}.png 0.5 8 4\n\t{{\n", text)
        self.assertEqual(text.replace(f"\tq3map_nicErode swtorfx/t/{name}.png 0.5 8 4\n", "").replace(f"_e{name}_500", ""), pack.shader(plain))

    def test_soft_particles(self):
        """The same picture twice: the second with the word that only a renderer with soft particles knows. Those that are not soft have the same text as ever."""
        plain = pack.of_particle(prt.Prt(particle(dict(BIT, Size2D="0.1"))))
        of = lambda kw: pack.softness(prt.Prt(particle(dict(BIT, Size2D="0.1"), **kw)))
        self.assertEqual([of(x) for x in SOFT], [(2000, 1000), (3000, 2000), (15, 580), (50000, 2000), None, None, None, (50000, 10)])
        self.assertIsNone(of({}))
        self.assertEqual([of(x) for x, on in HAZE], [(400, 1000) if on else None for x, on in HAZE])
        self.assertEqual([of(x) for x, on in WIDE], [(800, 1000) if on else None for x, on in WIDE])
        text = pack.shader(plain, soft=(2000, 1000))
        self.assertIn("\tcull\ttwosided\n\tq3map_nicSoft 124 1\n\t{\n", text)
        self.assertEqual(text.replace("\tq3map_nicSoft 124 1\n", "").replace("_s2000_1000", ""), pack.shader(plain))
        self.assertIn("q3map_nicSoft 0.93 0.58\n", pack.shader(plain, soft=(15, 580)))
        im = io.BytesIO()
        Image.new("RGBA", (4, 4), (255, 0, 0, 128)).save(im, "PNG")
        have = {"/art/fx/texture/x.dds": im.getvalue()}
        for i, kw in enumerate(({}, SOFT[0], SOFT[1])):                                                     # one picture, one plain material, two soft ones
            have[f"/art/fx/fxspec/x{i}.fxspec"] = effect(emitters=[item("e", _fxResourceName=f"/art/fx/particles/bit{i}.prt")])
            have[f"/art/fx/particles/bit{i}.prt"] = particle(dict(BIT, Size2D="0.1"), **kw)
        def text(*which):
            p = pack.Pack(have.get, "t")
            for i in which:
                p.add(f"x{i}")
            self.assertEqual(p.notes, [])
            return p.finish("b")["shaders/swtorfx_t.shader"].decode()
        self.assertEqual(text(0), pack.shader(plain))
        self.assertEqual((text(0, 1, 2).count("nicSoft"), text(0, 1, 2).count("swtorfx/m/")), (2, 3))
        self.assertEqual(text(1), pack.shader(plain) + "\n" + pack.shader(plain, soft=(2000, 1000)))

    def test_a_ribbon_is_always_added(self):
        """The rocks of Telekinetic Throw cover what is behind them; their ribbon has a picture on black and no alpha."""
        for kw in ({}, dict(DestBlend="D3DBLEND_INVSRCALPHA"), dict(SourceBlend="D3DBLEND_ONE"), dict(SourceBlend="D3DBLEND_ZERO", DestBlend="D3DBLEND_ZERO"),
                   dict(UseParticleHueing="true", ParticleHueColors="[0:#0,0,0,1:L][1:#1,0,0,1:L]O")):
            p = prt.Prt(particle(BIT, **dict(RIBBON, **kw)))
            m = pack.of_ribbon(p)
            self.assertEqual((m.hue, m.src, m.dst), ("", "SRCALPHA", "ONE"))
            self.assertIn("blendFunc GL_SRC_ALPHA GL_ONE\n", pack.shader(m))
            self.assertEqual(pack.of_particle(p) is None, kw.get("SourceBlend") == "D3DBLEND_ZERO")

    def test_ramp_is_baked_by_brightness(self):
        t, note = pack.ramp("[0:#0,0,0,1:L][0.5:#0,1,0,1:L][1:#1,1,1,1:L]O")
        self.assertEqual(note, "")
        np.testing.assert_allclose(t[[0, 255]], [[0, 0, 0], [1, 1, 1]])
        self.assertAlmostEqual(float(t[128][1]), 1, places=2)
        np.testing.assert_allclose(pack.ramp("#0.2,0.4,0.6,1")[0][[0, 255]], [[0.2, 0.4, 0.6]] * 2, atol=1e-6)      # one colour everywhere: the alpha gives the shape
        im = io.BytesIO()
        Image.fromarray(np.array([[[255, 255, 255, 40], [0, 0, 0, 255]]], np.uint8), "RGBA").save(im, "PNG")
        out = np.asarray(Image.open(io.BytesIO(pack.bake(im.getvalue(), "[0:#0,0,1,1:L][1:#1,0,0,1:L]O")[0])))
        self.assertEqual(out.tolist(), [[[255, 0, 0, 40], [0, 0, 255, 255]]])

    def test_icons(self):
        im = io.BytesIO()
        Image.new("RGBA", (52, 52), (10, 20, 30, 255)).save(im, "PNG")
        p = pack.Pack({"/resources/gfx/icons/some_icon.dds": im.getvalue()}.get, "t")
        for name, icon in (("swtor_x", "Some_Icon"), ("gone", "none"), ("../x", "some_icon"), ("x", "../some_icon"), ("Big", "some_icon")):
            p.icon(name, icon)
        files = p.finish("b")
        self.assertEqual([n for n in files if n.startswith("gfx/")], ["gfx/expforce/swtor_x.png"])
        out = Image.open(io.BytesIO(files["gfx/expforce/swtor_x.png"]))
        self.assertEqual((out.size, out.getpixel((9, 9))), ((64, 64), (10, 20, 30)))
        self.assertEqual((json.loads(files["swtorfx/t.json"])["icons"], len(p.notes)), ({"swtor_x": "some_icon"}, 4))

    def test_package(self):
        im = io.BytesIO()
        Image.new("RGBA", (4, 4), (255, 0, 0, 128)).save(im, "PNG")
        have = {"/art/fx/fxspec/x.fxspec": effect(emitters=[item("e", _fxResourceName="/art/fx/particles/emit.prt"), item("gone", _fxResourceName="/art/fx/particles/no.prt")]),
                "/art/fx/particles/emit.prt": particle(EMIT), "/art/fx/particles/bit.prt": particle(BIT, BloomMode="HIGH"), "/art/fx/texture/x.dds": im.getvalue()}
        p = pack.Pack(have.get, "t")
        p.add("x", "short")
        files = p.finish("b")
        m = pack.of_particle(prt.Prt(have["/art/fx/particles/bit.prt"]))
        self.assertIn(f"swtorfx/t/{m.image}.png", files)
        self.assertIn(b"glow", files["shaders/swtorfx_t.shader"])
        self.assertEqual(files["ext_data/swtorfx.cfg"], b'short "/art/fx/fxspec/x.fxspec"\n')
        self.assertEqual(p.notes, ["missing /art/fx/fxspec/x.fxspec > /art/fx/particles/no.prt"])
        self.assertTrue(all(len(n) < 64 for n in files))
        with tempfile.TemporaryDirectory() as d:
            a, b = os.path.join(d, "a.pk3"), os.path.join(d, "b.pk3")
            pack.write(a, files)
            pack.write(b, files)
            self.assertEqual(pathlib.Path(a).read_bytes(), pathlib.Path(b).read_bytes())
            with zipfile.ZipFile(a) as z:
                self.assertEqual(sorted(z.namelist()), sorted(files))


if __name__ == "__main__":
    unittest.main()
