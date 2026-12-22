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
                now.append(dict(x=float(f[1]), y=float(f[2]), z=float(f[3]), w=float(f[5]), a=float(f[13]), cell=f[15]))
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

    def test_most_at_once(self):
        self.assertEqual(max(self.counts(self.one(), dict(EmitFrequency="0.01", MaxActiveEmissions="4")).values()), 4)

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
    def frames(self, how="NORMAL", emit=None, bit=None, *args):
        go = effect(emitters=[item("e", _fxResourceName="/art/fx/particles/emit.prt", _fxHowToStop=how, _fxAttachTo="NOTHING", _fxStartLoc="CASTER",
                                   _fxTargetName="TARGET", _fxSpeed="1", _fxTolerance="0")])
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

    def test_lightning_over_time(self):
        # the ramp's start is a curve with its own time: the whole arc is dark at first, then all of it is bright. Its ends are where the bones are
        zap = item("z", _fxTextureName="art/fx/texture/arc", _fxAttachTo="CASTER", _fxTargetName="TARGET", _fxLightningLengthColorRampStart="[0:-1:S][0.5:0:S][1:0:L]O;1.0",
                   _fxEnvelopeShape="[0:0:L][0.5:1:L][1:0:L]O", _fxEnvelopeMinRadius="0.1", _fxEnvelopeMaxRadius="0.1", _fxCPointSpacing="0.2", _fxTessellationDist="0.1",
                   _fxEnvelopeWidthAmt="[0:0:S][0.5:1:S][1:1:L]O;1.0", _fxEnvelopeHeightAmt="0", _fxCPointRecreateTime="0.1")
        f = self.frames([], {"_fxLightningList": [zap]})
        for t, bright, ramp in ((0.2, 0, -0.648), (0.7, 1, 0)):
            points = f[t]["strips"][0][-1]
            self.assertEqual({round(p[9], 3) for p in points}, {ramp}, t)
            self.assertEqual(([round(x, 3) for x in points[0][:3]], [round(x, 3) for x in points[-1][:3]]), ([0, 0, 0], [0, 0, 2]))
            self.assertEqual(max(abs(p[0]) for p in points) > 0.05, bool(bright), t)

    def test_facing(self):
        f = self.frames([self.part(_fxAttachTo="TARGET", _fxFacing="true", _fxTargetName="CASTER")], None, None, dict(OrientationAxis="NONE"))
        s, = f[0.5]["sprites"]
        self.assertEqual(([round(x, 3) for x in s[6]], [round(x, 3) for x in s[7]]), ([-1, 0, 0], [0, 1, 0]))

    def test_model_fades(self):
        m = item("m", _fxResourceName=r"\art\x.gr2", _fxAttachTo="CASTER", _fxAttachPosition="(0,1,0)", _fxScale="(1,2,3)", _fxHowToStartModel="FADE_IN", _fxFadeInTime="0:00:00.200",
                 _fxHowToStopModel="FADE_OUT", _fxFadeOutTime="0:00:00.400")
        f = self.frames([], {"_fxModelList": [m]}, None, None, "stop=0.5")
        a = {t: [round(x[7][3], 3) for x in f[t]["meshes"]] for t in f}
        self.assertEqual([a.get(t) for t in (0.1, 0.4, 0.6, 0.7)], [[0.5], [1], [0.75], [0.5]])
        self.assertFalse(a.get(0.95))
        n, _, at, *_, scale, _ = f[0.4]["meshes"][0]
        self.assertEqual((n, at, scale), ("%016x" % tor.key("/art/x.gr2"), [0, 1, 0], [1, 2, 3]))
        f = self.frames([], {"_fxModelList": [item("m", _fxResourceName="/art/x.gr2", _fxAttachTo="CASTER")], "_fxModelFaderList": [item("f", _fxAssetName="m", _mfDuration="0:00:00.400")]})
        self.assertEqual([[round(x[7][3], 3) for x in f[t]["meshes"]] for t in (0.1, 0.3, 0.8)], [[0.75], [0.25], []])

    def test_quarters_of_a_sheet(self):
        # 1 top left, 2 bottom left, 4 top right, 8 bottom right; cells are counted row by row
        many = dict(STILL, NumberToEmit="60")
        for mask, cells in (("1", {0}), ("2", {2}), ("4", {1}), ("8", {3}), ("10", {2, 3}), ("15", {0, 1, 2, 3})):
            s = self.frames([self.part()], None, many, dict(TextureNumber=mask))[0.1]["sprites"]
            self.assertEqual(({x[15] for x in s}, {(x[3], x[4]) for x in s}), (cells, {(2, 2)}), mask)
        for size, cells in ((dict(), 1), (dict(TextureNumber="15", RowSize="8", ColumnSize="8"), 64)):             # the whole picture; a flipbook of its own
            s, = self.frames([self.part()], None, None, size)[0.1]["sprites"]
            self.assertEqual((s[3] * s[4], s[15]), (cells, 0))


class Materials(unittest.TestCase):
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
                 dict(BloomMode="FULLBASE_MEDIUM", BackFace="false"), dict(DestBlend="D3DBLEND_INVSRCALPHA", TextureName="Art/FX/y.PSD"), dict(SourceBlend="D3DBLEND_ONE"), RIBBON,
                 dict(RIBBON, DestBlend="D3DBLEND_INVSRCALPHA"), dict(RIBBON, SourceBlend="D3DBLEND_ONE"), dict(RIBBON, SourceBlend="D3DBLEND_ZERO", DestBlend="D3DBLEND_ZERO"),
                 dict(RIBBON, TrailTexture="", BackFace="false", UseParticleHueing="true", ParticleHueColors="[0:#0,0,0,1:L][1:#1,0,0,1:L]O"), dict(RIBBON, TrailDecay="0"))]
        zap = f"<f name='_fxLightningList'><e>{item('z', _fxTextureName='art/fx/texture/arc', _fxUseTextureHueing='true', _fxTextureHueRamp='#1,0,0,1', _fxUseAlphaBlend='true')}</e></f>"
        cases.append(("/z.fxspec", effect(top=zap)))
        block = lambda b: struct.pack("<I", len(b)) + b
        r = subprocess.run([TOOL, "keys"], input=b"".join(block(n.encode()) + block(d) for n, d in cases), capture_output=True, timeout=20).stdout
        for name, d in cases:
            n = struct.unpack_from("<I", r)[0]
            got, r = r[4:4 + n].decode().split(), r[4 + n:]
            m = [pack.of_particle(prt.Prt(d)), pack.of_ribbon(prt.Prt(d))] if name.endswith("prt") else [pack.of_zap(x) for x in graph.build(FxSpec(d)).nodes if x.kind == "zap"]
            self.assertEqual(got, ["%016x" % tor.key(name)] + [x.key for x in m if x])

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
