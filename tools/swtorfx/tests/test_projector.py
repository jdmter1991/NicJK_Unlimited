"""Projectors: when they shine, where, how strongly, and how a surface is cut for them. The expected values are worked out by hand."""
import io
import json
import struct
import subprocess
import unittest

import numpy as np
from PIL import Image

from swtorfx import graph, pack
from swtorfx.fxspec import FxSpec
import test_particle
from test_graph import effect, item

DOWN = dict(_fxProjectionTexture="/art/fx/texture/ring.dds", _fxProjectionShape="PLANAR", _fxAttachRotation="(-90,0,0)", _fxScale="(4,2,1)")
TOOL = test_particle.TOOL


@unittest.skipUnless(TOOL, "SWFX_TOOL is not set")
class Projectors(unittest.TestCase):
    frames = test_particle.Moves.frames

    def shines(self, t=0.5, *args, **kw):
        f = self.frames([], {"_fxProjectorList": [item("p", **{**DOWN, **kw})]}, None, None, *args)
        return f[t]["shines"]

    def test_scale_is_the_whole_width_and_it_looks_along_z(self):
        (s,) = self.shines()
        (l,) = s["layers"]
        self.assertEqual((l["half"], s["reach"], s["additive"], s["two"], s["onto"]), ([2, 1, 0.5], [2, 1, 0.5], 1, 1, 1))
        self.assertAlmostEqual(abs(s["z"][1]), 1, 5)
        self.assertEqual((l["uv"], l["middle"]), ([0.5, 0.5], 1))

    def test_slopes(self):
        flat = lambda **kw: self.shines(**kw)[0]["layers"][0]["middle"]
        side = dict(_fxAttachRotation="(-45,0,0)")
        self.assertAlmostEqual(flat(**side), (2 ** -0.5 - 0.5) / (np.cos(np.radians(20)) - 0.5), 4)       # 20 and 60 degrees are the defaults
        self.assertEqual(flat(**side, _fxFalloffAngleStart="10", _fxFalloffAngleStop="40"), 0)
        self.assertEqual(flat(**side, _fxFalloffAngleStart="90", _fxFalloffAngleStop="90"), 1)
        self.assertEqual(flat(**side, _fxFalloffAngleStart="360", _fxFalloffAngleStop="360"), 1)
        self.assertEqual(flat(_fxAttachRotation="(90,0,0)", _fxProjectTwoSided="false"), 0)                  # from below
        self.assertEqual(flat(_fxAttachRotation="(90,0,0)"), 1)

    def test_seen_from_the_front_and_from_the_side(self):
        self.assertAlmostEqual(self.shines(_fxFresnelFacing="0.25", _fxFresnelEdge="1")[0]["layers"][0]["middle"], 0.25, 5)
        self.assertAlmostEqual(self.shines(_fxFresnelFacing="[.0:.0:L][1.0:1.0:L]O;2.0")[0]["layers"][0]["middle"], 0.25, 5)      # half a second

    def test_a_product_with_nothing_is_not_drawn(self):
        two = dict(_fxProjectionShape="DUAL_PLANAR", _fxProjectionTexture_layer1="/art/fx/texture/wrap.dds", _fxProjectionColor_layer1="#.0,.0,.0,1.0")
        self.assertEqual([len(self.shines(**two, _fxBlendMode_layer1=j)) for j in ("MULT", "ADD")], [0, 1])

    def test_colour_power_and_scrolling(self):
        (s,) = self.shines(_fxProjectionColor="[.0:#1.0,.0,.5,1.0:L][1.0:#.0,1.0,.5,.0:L]O;1.0", _fxProjectionColorIntensity="3", _fxUScrollRate=".25", _fxVScrollRate="-3")
        np.testing.assert_allclose(s["layers"][0]["color"], [1.5, 1.5, 1.5, 0.5], atol=1e-4)
        np.testing.assert_allclose(s["layers"][0]["uv"], [0.625, 0], atol=1e-4)

    def test_fades_and_lingers_only_when_it_says_so(self):
        fade = dict(_fxFadeIn="[.0:.0:L][1.0:1.0:L]O;0.4", _fxFadeOut="[.0:1.0:L][1.0:.0:L]O;0.4", stop="ONFXSTART", xdelay="0:00:00.500")
        f = self.frames([], {"_fxProjectorList": [item("p", _fxHowToStart="FADEIN", _fxHowToStop="FADEOUT", **DOWN, **fade)]})
        alpha = lambda f, t: f[t]["shines"][0]["layers"][0]["color"][3] if f[t]["shines"] else 0
        for t, a in ((0.1, 0.25), (0.45, 1), (0.6, 0.75), (0.8, 0.25), (0.95, 0)):
            self.assertAlmostEqual(alpha(f, t), a, 3, t)
        f = self.frames([], {"_fxProjectorList": [item("p", **DOWN, **fade)]})
        self.assertEqual([alpha(f, t) for t in (0.1, 0.45, 0.6)], [1, 1, 0])

    def test_second_layer_has_its_own_turn_and_size(self):
        two = dict(_fxProjectionShape="DUAL_PLANAR", _fxProjectionTexture_layer1="/art/fx/texture/wrap.dds", _fxBlendMode_layer1="MULT")
        (s,) = self.shines(**two, _fxAnimatedRotation_layer1="[.0:.0:L][1.0:3.14159265:L]O;1.0", _fxAnimatedScale_layer1="(0.5,0.5,1)")
        a, b = s["layers"]
        self.assertEqual((s["join"], a["half"], b["half"], a["x"]), ("m", [2, 1, 0.5], [1, 0.5, 0.5], [1, 0, 0]))
        self.assertAlmostEqual(abs(b["x"][2]), 1, 4)                                                        # a quarter turn on the ground
        self.assertEqual(s["reach"][:2], [2, max(1, round(1.25 ** 0.5, 5))])
        self.assertEqual(len(self.shines(**{**two, "_fxProjectionShape": "PLANAR"})[0]["layers"]), 1)

    def test_the_box_stands_still_while_the_picture_turns(self):
        # on a part that spins about the projector's axis; the engine cuts the map anew whenever the box moves
        self.more = {"turner": dict(ParticleType="DUMMY_EMITTER", DeltaRotation3D="(0,1,0)")}
        self.addCleanup(self.__dict__.pop, "more", None)
        dummy = item("d", _fxResourceName="/art/fx/particles/turner.prt", _fxAttachTo="CASTER")
        def shines(**kw):
            f = self.frames([dummy], {"_fxProjectorList": [item("p", **{**DOWN, "_fxAttachTo": "d", **kw})]}, None, None, "step=0.1")
            return {t: f[t]["shines"][0] for t in (0.2, 0.5, 1.0)}
        s = shines()
        for t in s:
            np.testing.assert_allclose(s[t]["layers"][0]["x"], [np.cos(t), 0, -np.sin(t)], atol=1e-4)
            self.assertEqual((s[t]["layers"][0]["half"], s[t]["reach"]), ([2, 1, 0.5], [round(5 ** 0.5, 5)] * 2 + [0.5]))        # it holds the picture at every angle
        self.assertEqual(len({str((s[t]["x"], s[t]["z"], s[t]["pos"])) for t in s}), 1)
        for x in shines(_fxAnimatedPosition="(0.5,0,0)").values():                                                                # a layer beside the middle goes round it
            self.assertEqual(x["reach"], [round(5 ** 0.5 + 1, 5)] * 2 + [0.5])
        for other in (dict(_fxAttachPosition="(1,0,0)"), dict(_fxProjectOnObjects="false", _fxProjectOnCaster="true")):              # it moves; it does not shine on the map
            for x in shines(**other).values():
                self.assertEqual((x["reach"], x["x"]), ([2, 1, 0.5], x["layers"][0]["x"]))

    def test_what_it_shines_on(self):
        on = lambda **kw: self.shines(**kw)[0]["onto"]
        self.assertEqual(on(_fxProjectOnObjects="false", _fxProjectOnCaster="true", _fxProjectOnTarget="true"), 6)
        self.assertEqual(on(_fxProjectOnObjects="false", _fxProjectOnHeightmaps="true"), 1)
        self.assertEqual(on(_fxProjectOnModelsInFxOnly="true"), 16)

    def test_a_surface_is_cut_into_cells(self):
        def cut(reach, points):
            r = subprocess.run([TOOL, "cut", *map(str, reach), *(str(x) for p in points for x in p)], capture_output=True, timeout=10)
            return [np.array(c) for c in json.loads(r.stdout)]

        def area(p):
            return np.linalg.norm(sum(np.cross(p[i] - p[0], p[i + 1] - p[0]) for i in range(1, len(p) - 1))) / 2
        cells = cut((1, 0.5), [(-9, 0, -9), (-9, 0, 9), (9, 0, 9), (9, 0, -9)])
        self.assertEqual(len(cells), 256)
        self.assertAlmostEqual(sum(map(area, cells)), 2, 3)
        self.assertLess(max(np.ptp(c[:, 0]) for c in cells), 0.1251)
        slope = [(-0.7, 0.2, 0.1), (0.3, 0.4, 0.4), (0.6, -0.3, -0.35)]
        self.assertAlmostEqual(sum(map(area, cut((1, 0.5), slope))), area(np.array(slope)), 4)
        self.assertEqual(cut((1, 0.5), [(5, 0, 5), (6, 0, 5), (6, 0, 6)]), [])


    def spot(self, shape, tile, half, point, normal, falloff=0):
        r = subprocess.run([TOOL, "spot", shape, *(str(x) for part in (tile, half, point, normal, (falloff,)) for x in part)], capture_output=True, timeout=10)
        return np.array(json.loads(r.stdout))

    def test_a_cube_lays_its_picture_on_from_three_sides(self):
        got = self.spot("c", (1, 2), (1, 2, 1), (0.5, 0.4, -0.2), (0.6, 0, 0.8))
        np.testing.assert_allclose(got[:, 2], [0.36, 0, 0.64], atol=1e-5)
        np.testing.assert_allclose(got[:, :2], [[0.6, 0.3], [0.75, 0.3], [0.75, 0.6]], atol=1e-5)             # y z, x z, x y; the last one with the first rate twice
        n = np.array((0.5, 0.2, -0.2)) / np.linalg.norm((0.5, 0.2, -0.2))                                     # falloff: how far it looks away from the middle
        self.assertAlmostEqual(self.spot("c", (1, 1), (1, 2, 1), (0.5, 0.4, -0.2), n, 1)[:, 2].sum(), 1, 5)
        self.assertEqual(self.spot("c", (1, 1), (1, 2, 1), (0.5, 0.4, -0.2), -n, 1)[:, 2].sum(), 0)

    def test_the_figure_at_rest_carries_its_picture(self):
        got = self.spot("s", (1, 2), (0.5, 0.5, 0.5), (0.1, 0.2, 0.3), (0, 1, 0))
        np.testing.assert_allclose(got[:, 2], np.array([0.25, 1, 0.25]) / 1.5, atol=1e-5)                       # normals count from 0 to 1, as they are stored
        np.testing.assert_allclose(got[:, :2], [[0.8, 0.6], [0.2, 0.6], [0.2, 0.8]], atol=1e-5)
        np.testing.assert_allclose(self.spot("s", (1, 1), (0.5, 0.5, 0.5), (0.1, 0.2, 0.3), (0, -1, 0))[:, 2], [0.5, 0, 0.5], atol=1e-5)

    def test_shapes_and_their_layers(self):
        def shapes(shape):
            return "".join(l["shape"] for l in self.shines(_fxProjectionShape=shape, _fxProjectionTexture_layer1="/art/fx/texture/wrap.dds")[0]["layers"])
        self.assertEqual([shapes(x) for x in ("PLANAR", "DUAL_PLANAR", "CUBE", "STATICCUBE", "STATICCUBE_PLANAR", "UVSPACE", "CYLINDER")], ["p", "pp", "c", "s", "sp", "u", "p"])


class Packing(unittest.TestCase):
    def png(self, a):
        out = io.BytesIO()
        Image.fromarray(a, "RGBA").save(out, "PNG")
        return out.getvalue()

    def test_materials_of_both_layers(self):
        two = dict(DOWN, _fxProjectionShape="DUAL_PLANAR", _fxProjectionTexture_layer1="/art/fx/texture/wrap.dds", _fxProjectionType="ALPHABLEND")
        n = [x for x in graph.build(FxSpec(effect(top="<f name='_fxProjectorList'><e>" + item("p", **two) + "</e></f>"))).nodes if x.kind == "projector"][0]
        a, b = pack.of_projector(n)
        self.assertEqual([a.texture, b.texture, a.dst], ["/art/fx/texture/ring.dds", "/art/fx/texture/wrap.dds", "INVSRCALPHA"])
        self.assertIn("polygonOffset", pack.shader(a, True))
        self.assertNotIn("polygonOffset", pack.shader(a))

    def test_small_picture_says_what_it_lost(self):
        plain = np.full((128, 128, 4), 200, np.uint8)
        fine = plain.copy()
        fine[::2, :, :3] = 0
        p, f = pack.small(self.png(plain)), pack.small(self.png(fine))
        self.assertEqual((p[:4], len(p)), (b"SWG1", 8 + 32 * 32 * 4))
        self.assertLess(struct.unpack_from("<f", p, 4)[0], 0.001)
        self.assertGreater(struct.unpack_from("<f", f, 4)[0], 0.2)


if __name__ == "__main__":
    unittest.main()
