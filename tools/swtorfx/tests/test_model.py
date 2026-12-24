"""Models: the .gr2 reader, the layers of a material and the file the engine reads, on made-up data (no game data)."""
import io, math, os, pathlib, random, struct, subprocess, sys, tempfile, unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[2]))
import numpy as np  # noqa: E402
from PIL import Image  # noqa: E402
from swtorfx import gr2, model, nodexml, pack  # noqa: E402

TOOL = os.environ.get("SWFX_TOOL")


def gr2_file(verts, tris, material="m", flags=0x2F, extra=b""):
    """verts: (position, normal, [coordinates])"""
    size = 24 + 4 * (bool(flags & 0x40) + bool(flags & 0x80) + bool(flags & 0x10))
    vb = b"".join(struct.pack("<3f", *p) + bytes(int(round(x * 127 + 127)) for x in n) + b"\xff" + bytes(4) + (b"\xff\0\0\xff" if flags & 0x10 else b"")
                  + b"".join(struct.pack("<2e", *t) for t in uv) for p, n, uv in verts)
    assert len(vb) == size * len(verts)
    at = 0x70
    mesh, mats, piece = at, at + 0x40, at + 0x48
    pv = piece + 0x30
    pi = pv + len(vb)
    ib = b"".join(struct.pack("<3H", *t) for t in tris)
    names = pi + len(ib)
    head = struct.pack("<4sIII", b"GAWB", 5, 3, 0) + struct.pack("<II4H", 10, 0, 1, 1, 0, 0) + bytes(0x30) + struct.pack("<4Q", 0, mesh, mats, 0)
    body = struct.pack("<QfHHIIIIQQQQ", names, 0, 1, 0, flags, size, len(verts), len(tris) * 3, pv, piece, pi, 0) + struct.pack("<Q", names + 5)
    body += struct.pack("<IIiI8f", 0, len(tris), 0, 0, *[0.0] * 8)
    return head + body + vb + ib + b"mesh\0" + material.encode() + b"\0" + extra


UP = (0, 1, 0)
QUAD = [((0, 0, 0), UP, [(0, 0)]), ((1, 0, 0), UP, [(1, 0)]), ((1, 0, 1), UP, [(1, 1)]), ((0, 0, 1), UP, [(0, 1)])]
TRIS = [(0, 1, 2), (0, 2, 3)]


def mat(derived, alpha="Add", two="False", **kw):
    inputs = "".join(f"<input><semantic>{k}</semantic><type>x</type><value>{v}</value><variable /></input>" for k, v in kw.items())
    return f"<Material><Derived>{derived}</Derived><AlphaMode>{alpha}</AlphaMode><IsTwoSided>{two}</IsTwoSided>{inputs}</Material>".encode()


def image(rgba, size=(4, 4)):
    im = io.BytesIO()
    (Image.new("RGBA", size, rgba) if isinstance(rgba, tuple) else Image.fromarray(np.array(rgba, np.uint8), "RGBA")).save(im, "PNG")
    return im.getvalue()


class Convert(unittest.TestCase):
    def look(self, m, **pics):
        tex = {k: np.asarray(Image.open(io.BytesIO(image(v))).convert("RGBA"), np.float32) / 255 for k, v in pics.items()}
        return model.look(model.material(m), tex.get)

    def test_reader(self):
        m, = gr2.read(gr2_file(QUAD, TRIS))
        self.assertEqual((m.name, m.stride, m.pos[2].tolist(), m.normal[0].tolist(), len(m.uvs), m.uvs[0][3].tolist()), ("mesh", 24, [1, 0, 1], [0, 127 / 128, 0], 1, [0, 1]))
        self.assertEqual((m.pieces[0].material, m.pieces[0].triangles.tolist()), ("m", [list(t) for t in TRIS]))
        three = [(p, n, [t, (0.5, 0.5), (0.25, 0)]) for p, n, (t,) in QUAD]
        for flags in (0xEF, 0xFF):                                              # 0x10: a colour stands before the coordinates
            m, = gr2.read(gr2_file(three, TRIS, flags=flags))
            self.assertEqual(([u[1].tolist() for u in m.uvs], len(m.color)), ([[1, 0], [0.5, 0.5], [0.25, 0]], 4 if flags == 0xFF else 0))

    def test_damaged(self):
        d, r = gr2_file(QUAD, TRIS), random.Random(1)
        for i in range(400):
            b = bytearray(d[:r.randrange(len(d))] if i % 4 == 0 else d)
            if i % 4:
                b[r.randrange(len(b))] ^= 1 << r.randrange(8)
            try:
                gr2.read(bytes(b))
            except nodexml.FormatError:
                pass

    def test_formula_of_the_animated_material(self):
        m = mat("AnimatedUV", DiffuseMap="a", AnimatedTexture1="b", AnimatedTexture2="c", FresnelGradient="g", animTexTint0="0.5,1,2,1", animTexTint1="2", animTexTint2="1,0.5,1,0.5",
                animFresnelHue0="1,1,1,1", animFresnelHue1="4,0,0,0.5", animTexUVScrollSpeed0="0.1,0", animTexRotationSpeed1="-3", animTexUVScrollSpeed2="0,1")
        k = self.look(m, a=(102, 102, 102, 255), b=(153, 153, 153, 255), c=(255, 255, 255, 128), g=(255, 255, 255, 255))
        base, over = k.layers                                                   # layer 1 has one colour, so it is all in the base
        np.testing.assert_allclose(base.image[0, 0], [1, 1, 1, 1], atol=0.01)   # (0.4 * tint + 0.1) * 4, cut at 1
        self.assertEqual((base.blend, base.uv, base.masks, over.blend, over.uv, over.masks), (model.LIGHT, 0, ((1, model.HIDE),), model.OVER_LIGHT, 2, ()))
        self.assertAlmostEqual(over.grid[3, 3, 3] / 255, 0.25, places=2)
        self.assertEqual((base.move[8:], over.move[8:], base.hue), ((0.1, 0), (0, 1), [0.25, 0.25, 0.25, 1, 1, 0, 0, 0.5]))
        self.assertTrue(k.light and not k.lit)

    def test_what_is_only_brighter_is_added(self):
        two = [[[0, 0, 0, 255], [255, 255, 255, 255]]]
        k = self.look(mat("AnimatedUV", DiffuseMap="a", AnimatedTexture1="b", animTexTint1="1"), a=(51, 51, 51, 255), b=two)
        np.testing.assert_allclose(k.layers[0].image[0, 0, :3], [0.2] * 3, atol=0.01)
        np.testing.assert_allclose(k.layers[1].image[0, :, 0], [0, 0.25], atol=0.01)
        self.assertEqual((k.layers[1].uv, k.layers[1].blend), (1, model.LIGHT))

    def test_what_is_nearly_all_glow(self):
        pics = dict(a=(102, 102, 102, 255), b=(0, 0, 0, 230))
        k = self.look(mat("AnimatedUV", DiffuseMap="a", AnimatedTexture2="b", bloomMaterialParams="0,10"), **pics)
        self.assertEqual((len(k.layers), k.layers[0].glow, k.layers[0].masks), (1, True, ()))         # nothing hides it, and it glows
        self.assertAlmostEqual(float(k.layers[0].image[0, 0, 0]), 0.4 * 10 * (1 - 230 / 255), delta=0.02)
        k = self.look(mat("AnimatedUV", DiffuseMap="a", AnimatedTexture2="b", bloomMaterialParams="1,2"), **pics)
        self.assertFalse(k.layers[0].glow)
        self.assertEqual(len(k.layers[0].masks), 1)
        self.assertIn("\t\tglow\n", model.shader("x", "y", model.LIGHT, "", True))
        self.assertNotIn("glow", model.shader("x", "y", model.LIGHT))

    def vfx(self, alpha="Add", **kw):
        pics = dict(a=(128, 128, 128, 255), b=(51, 102, 204, 128))
        pics.update({k: kw.pop(k) for k in ("a", "b") if k in kw})
        return self.look(mat("AnimatedVFX", alpha, DiffuseMap="a", AnimatedTexture1="b", **{"Layer2Enable": "True", **kw}), **pics)

    def test_blend_modes_that_stand_still_are_put_together(self):
        a, b, m = np.array([0.5] * 3), np.array([0.2, 0.4, 0.8]), 0.5
        want = {0: a, 1: a * (1 - m) + b * m, 2: a + b, 3: np.clip(a - b, 0, 1), 4: a * b, 5: 2 * a * b, 6: b}
        for mode, c in want.items():
            k = self.vfx(LayerBlendModes=f"{mode},1,1,1")
            layer, = k.layers
            np.testing.assert_allclose(layer.image[0, 0, :3], np.clip(c, 0, 1), atol=0.01, err_msg=str(mode))
        for mode, c in {1: 1, 4: m, 0: 1, 6: m}.items():                        # alpha apart from the colour
            self.assertAlmostEqual(float(self.vfx("Full", LayerBlendModes=f"0,{mode},1,1").layers[0].image[0, 0, 3]), c, delta=0.01)

    def test_layers_that_move_apart(self):
        k = self.vfx(LayerBlendModes="5,1,1,1", Layer1Pan="0.25,0.5,1,2", Layer2Rot="0.5,0.5,90,0.5", Layer1Tile="1,2,3,4")
        one, two = k.layers
        self.assertEqual((one.masks, one.move, two.image), (((1, model.TINT),), (1, 2, 0.25, -0.5, 0.5, 0.5, 0, 0, 1, -2), None))
        np.testing.assert_allclose(one.image[0, 0, :3], [1] * 3, atol=0.01)     # twice the product
        np.testing.assert_allclose(two.move, (3, 4, 0, 0, 0.5, 0.5, math.pi / 2, math.pi, 0, 0))
        np.testing.assert_allclose(two.grid[0, 0] / 255, [0.2, 0.4, 0.8, 0.5], atol=0.01)
        k = self.vfx("Full", LayerBlendModes="2,4,1,1", Layer1Pan="0,0,1,0")
        self.assertEqual([(l.blend, l.masks) for l in k.layers], [(model.OVER, ((1, model.ALPHA),)), (model.OVER_LIGHT, ((0, model.ALPHA),))])

    def test_colour_of_the_edge(self):
        kw = dict(Layer2Enable="False", FresnelEnable="True", FresnelParams="0,2,1,0", animFresnelHue0="0,0,0,1", animFresnelHue1="0.5,1,1,0.5")
        k = self.vfx(FresnelBlendModes="4,1,0,0", **kw)
        self.assertEqual((k.ramp[0], k.ramp[-1], round(k.ramp[16], 4), k.layers[0].hue), (1, 0, 0.25, [0, 0, 0, 1, 0.5, 1, 1, 1]))       # nothing from the front, all at the edge
        base, edge = self.vfx(FresnelBlendModes="1,1,0,0", **kw).layers
        self.assertEqual((base.hue, edge.hue, edge.blend), ([0, 0, 0, 1, 0.5, 0.5, 0.5, 1], [0, 0, 0, 1, 0.25, 0.5, 0.5, 1], model.LIGHT))
        k = self.vfx("Full", FresnelBlendModes="0,4,0,0", **kw)
        self.assertEqual(k.layers[0].hue, [1, 1, 1, 1, 1, 1, 1, 0.5])

    def test_colour_changes_of_a_layer(self):
        kw = dict(Layer2Enable="False", a=(255, 0, 0, 64))
        for hsla, c in (("0.333333,1,1,1", [0, 1, 0]), ("0,0,1,1", [0.299] * 3), ("0,1,0.5,1", [0.5, 0, 0])):
            np.testing.assert_allclose(self.vfx(Layer1HSLA=hsla, **kw).layers[0].image[0, 0, :3], c, atol=0.01)
        k = self.vfx("Full", Layer1TintOnly="True", Layer1AlphaInvert="True", Layer1TintDistortionStrength="0,1,0,0", **kw)
        np.testing.assert_allclose(k.layers[0].image[0, 0], [0, 1, 0, 0.75], atol=0.01)

    def test_noise_that_bends_the_layers(self):
        bend = dict(DistortionEnable="True", RotationMap1="b", DistortionPan="0.25,0.5,1,2", DistortionRot="0.5,0.25,180,0.5", Layer3Tile="1,1,3,0.5", Layer1TintDistortionStrength="1,1,1,0.2")
        one, two = self.vfx(Layer1Pan="0,0,1,0", LayerBlendModes="2,1,1,1", **bend).layers
        noise, strength, move = one.warp
        np.testing.assert_allclose(noise[0, 0], [128 / 255, 102 / 255, 0, 1], atol=1e-6)                        # x is in the alpha of the noise, y in its green
        np.testing.assert_allclose(move, (3, 0.5, 0.25, -0.5, 0.5, 0.25, math.pi, math.pi, 1, -2))
        self.assertEqual((strength, two.warp), (0.2, None))
        plain, _ = self.vfx(Layer1Pan="0,0,1,0", LayerBlendModes="2,1,1,1").layers
        self.assertEqual((one.move, one.image.tolist(), plain.warp), (plain.move, plain.image.tolist(), None))
        # layers that stand still are one picture, which can be bent only when they all bend alike
        self.assertIsNotNone(self.vfx(Layer2TintDistortionStrength="1,1,1,0.2", **bend).layers[0].warp)
        for more in ({}, dict(Layer2TintDistortionStrength="1,1,1,0.2", Layer1Tile="2,1,1,1")):
            k = self.vfx(**bend, **more)
            self.assertEqual((k.layers[0].warp, "without its distortion" in k.note), (None, True))
        for more in (dict(TextureProjectionModes="1,1,1,4"), dict(RotationMap1="gone")):                        # laid on in another way; no picture
            k = self.vfx(Layer1Pan="0,0,1,0", **{**bend, **more})
            self.assertEqual((k.layers[0].warp, "without its distortion" in k.note), (None, True))

    def test_kinds(self):
        for derived, alpha, blend, lit in (("Uber", "None", model.SOLID, True), ("Uber", "Test", model.TEST, True), ("EmissiveOnly", "Add", model.LIGHT, False), ("DiffuseFlat", "Full", model.OVER, True)):
            k = self.look(mat(derived, alpha, DiffuseMap="a"), a=(255, 0, 0, 100))
            self.assertEqual((k.layers[0].blend, k.lit), (blend, lit), derived)
        self.assertEqual(self.look(mat("Uber", "None", DiffuseMap="a"), a=(9, 9, 9, 100)).layers[0].image[0, 0, 3], 1)
        self.assertIsNone(self.look(mat("Uber", "None", DiffuseMap="a"), a=(255, 255, 255, 0)))      # fx_transparent
        self.assertIsNone(self.look(mat("Uber", "None", DiffuseMap="gone")))


@unittest.skipUnless(TOOL, "SWFX_TOOL is not set")
class Engine(unittest.TestCase):
    def files(self, m, **pics):
        have = {"/x.gr2": gr2_file([(p, n, [t, t, t]) for p, n, (t,) in QUAD], TRIS, flags=0xEF), "/art/shaders/materials/m.mat": m}
        have.update({f"/{k}.dds": image(v) for k, v in pics.items()})
        return model.convert("/x.gr2", have.get, pack.text_key)

    def read(self, data, *more):
        with tempfile.TemporaryDirectory() as d:
            p = os.path.join(d, "x.swmdl")
            pathlib.Path(p).write_bytes(data)
            return subprocess.run([TOOL, "model", p, *more], capture_output=True, timeout=30)

    def test_core_reads_what_the_packer_writes(self):
        m = mat("AnimatedUV", two="True", DiffuseMap="/a", animTexUVScrollSpeed0="0.4,-0.2", animTexRotationSpeed0=str(2 * math.pi), animFresnelHue0="1,1,1,1", animFresnelHue1="0,0.5,1,1", FresnelGradient="/g",
                AnimatedTexture2="/c", animTexTint2="0,0,0,1")
        g = [[[x, x, x, 255] for x in range(256)]]
        f, s, notes = self.files(m, a=(255, 255, 255, 255), g=g, c=(0, 0, 0, 51))
        name, = [n for n in f if n.endswith(".swmdl")]
        r = self.read(f[name])
        self.assertEqual(r.returncode, 0, r.stdout)
        out = r.stdout.decode().splitlines()[1]
        self.assertIn("4 vertices 2 triangles two-sided light | ", out)
        layer = out.split(" | ")[1].split()
        self.assertEqual(layer[:3], [*s, "uv0", "mask1/1"])
        # a quarter turn of (0,0) about the middle, then a quarter of a second of scrolling
        np.testing.assert_allclose([float(x) for x in layer[4].split(",")], [1 + 0.1, 0 - 0.05], atol=1e-4)
        np.testing.assert_allclose([float(x) for x in layer[8].split(",")], [0.75, 0.875, 1, 1], atol=0.01)     # 0.5^2 on the gradient
        self.assertEqual(out.split(" | ")[2].split()[:2], ["-", "uv2"])                                                  # black: it has no texture of its own
        self.assertTrue(all(f"swtorfx/t/{x.split('swtorfx/t/')[1].split('.png')[0]}.png" in f for x in s.values()))

    def test_core_and_packer_move_a_layer_alike(self):
        kw = dict(Layer1Pan="0.25,0.5,0,0", Layer1Rot="0.5,0.25,30,0", Layer1Tile="3,2,1,1")
        f, _, _ = self.files(mat("AnimatedVFX", DiffuseMap="/a", **kw), a=(255, 255, 255, 255))
        d, = [v for k, v in f.items() if k.endswith(".swmdl")]
        at = [float(x) for x in self.read(d).stdout.decode().splitlines()[1].split(" at ")[1].split()[0].split(",")]
        ramp = np.dstack([np.arange(64.0)[None].repeat(64, 0) / 64, np.arange(64.0)[:, None].repeat(64, 1) / 64, np.zeros((64, 64)), np.ones((64, 64))])
        got = model._sample(ramp, (3, 2, 0.25, -0.5, 0.5, 0.25, math.radians(30), 0, 0, 0), np.zeros((1, 1)), np.zeros((1, 1)))[0, 0, :2]
        np.testing.assert_allclose((np.array(at) - got) % 1, [0.5 / 64] * 2, atol=1e-3)                          # a pixel's middle is half a pixel in

    def test_the_word_for_the_noise(self):
        kw = dict(DiffuseMap="/a", AnimatedTexture1="/b", Layer2Enable="True", LayerBlendModes="2,1,1,1", Layer1Pan="0,0,0.1,0.05", Layer1Tile="1,0.5,1,1")
        bend = dict(DistortionEnable="True", RotationMap1="/n", DistortionPan="0,0,0,-0.25", DistortionRot="0.5,0.05,0,0", Layer3Tile="1,1,2,1", Layer1TintDistortionStrength="1,1,1,0.2")
        pics = dict(a=(128, 128, 128, 255), b=(51, 102, 204, 255), n=(1, 200, 3, 90))
        plain, said, _ = self.files(mat("AnimatedVFX", **kw), **pics)
        f, s, notes = self.files(mat("AnimatedVFX", **kw, **bend), **pics)
        self.assertEqual((len(said), len(s), notes, "".join(said.values()).count("q3map")), (2, 3, [], 0))
        warped, = [n for n in s if n.endswith("_w")]
        line, = [x for x in s[warped].splitlines() if "q3map_nicWarp" in x]
        word, picture, *numbers = line.split()
        self.assertEqual([float(x) for x in numbers], [0.2, 1, 0.5, 0, 0, 0.5, 0.5, 0, 0, 0.1, -0.05, 2, 1, 0, 0, 0.5, 0.05, 0, 0, 0, 0.25])
        self.assertEqual(Image.open(io.BytesIO(f[picture])).getpixel((0, 0)), (90, 200, 0))
        self.assertEqual(s[warped].replace(line + "\n", "").replace("_w\n", "\n"), s[warped[:-2]])                                # the same without it
        self.assertLess(s[warped].index(line), s[warped].index("{", s[warped].index("{") + 1))                                # before the first stage
        self.assertEqual(len(set(said) & set(s)), 1)                                                                        # the layer that is not bent has its old name
        d, = [v for k, v in f.items() if k.endswith(".swmdl")]
        out = self.read(d).stdout.decode().splitlines()[1]
        self.assertEqual([x.split()[0:3:2] for x in out.split(" | ")[1:]], [[warped[:-2], "warped"], [*(set(said) & set(s)), "at"]])
        self.assertEqual(self.read(d, "damage").returncode, 0)

    def test_solid_ones_can_be_added(self):
        for alpha, more in (("None", True), ("Add", False), ("Full", False), ("Test", False)):
            f, s, _ = self.files(mat("Uber", alpha, DiffuseMap="/a"), a=(200, 100, 50, 255))
            plain, *extra = sorted(s)
            self.assertEqual(extra, [plain + "_a"] if more else [], alpha)
            d, = [v for k, v in f.items() if k.endswith(".swmdl")]
            self.assertEqual(" solid " in self.read(d).stdout.decode(), more, alpha)
        f, s, _ = self.files(mat("Uber", "None", DiffuseMap="/a"), a=(200, 100, 50, 255))
        plain, extra = (s[k] for k in sorted(s))
        self.assertEqual(extra, plain.replace("\n{", "_a\n{", 1).replace("GL_ONE_MINUS_SRC_ALPHA\n\t\tdepthWrite", "GL_ONE"))

    def test_the_version_of_the_file(self):
        # 2 = a layer names a second material: an engine from before that says that the version is wrong, not that the file is damaged
        noise = dict(DistortionEnable="True", RotationMap1="/n", Layer1TintDistortionStrength="1,1,1,0.2")
        a = (200, 100, 50, 255)
        for m, want in ((mat("Uber", "Add", DiffuseMap="/a"), b"SWM1"), (mat("Uber", "None", DiffuseMap="/a"), b"SWM2"),
                        (mat("AnimatedVFX", DiffuseMap="/a"), b"SWM1"), (mat("AnimatedVFX", DiffuseMap="/a", **noise), b"SWM2")):
            d, = [v for k, v in self.files(m, a=a, n=(1, 200, 3, 90))[0].items() if k.endswith(".swmdl")]
            self.assertEqual(d[:4], want)
            told = [self.read(v + d[4:]) for v in (b"SWM1", b"SWM2", b"SWM3")]
            self.assertEqual([r.returncode for r in told], [0, 0, 1])                                                        # there are packages with a 1 that have such layers too
            self.assertEqual(told[0].stdout.split(b"\n", 1)[1], told[1].stdout.split(b"\n", 1)[1])
            self.assertIn(b"not a model of this version", told[2].stdout)

    def test_damaged_and_empty(self):
        f, _, _ = self.files(mat("Uber", "None", DiffuseMap="/a"), a=(255, 255, 255, 0))
        d, = f.values()
        self.assertEqual((d, self.read(d).returncode), (b"SWM1\0\0\0\0", 0))
        f, _, _ = self.files(mat("Uber", "None", DiffuseMap="/a"), a=(255, 255, 255, 255))
        d, = [v for k, v in f.items() if k.endswith(".swmdl")]
        self.assertEqual(self.read(d, "damage").returncode, 0)
        self.assertEqual(self.read(d[:-1]).returncode, 1)
        self.assertEqual(self.files(None, a=(1, 1, 1, 1))[2][0], "/x.gr2: missing /art/shaders/materials/m.mat")


if __name__ == "__main__":
    unittest.main()
