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
        self.assertEqual((base.blend, base.uv, base.mask, base.keep, over.blend, over.uv, over.mask), (model.LIGHT, 0, 1, False, model.OVER_LIGHT, 2, -1))
        self.assertAlmostEqual(over.grid[3, 3] / 255, 0.25, places=2)
        self.assertEqual((base.move[8:], over.move[8:], k.hue), ((0.1, 0), (0, 1), [0.25, 0.25, 0.25, 1, 1, 0, 0, 0.5]))
        self.assertTrue(k.light and not k.lit)

    def test_what_is_only_brighter_is_added(self):
        two = [[[0, 0, 0, 255], [255, 255, 255, 255]]]
        k = self.look(mat("AnimatedUV", DiffuseMap="a", AnimatedTexture1="b", animTexTint1="1"), a=(51, 51, 51, 255), b=two)
        np.testing.assert_allclose(k.layers[0].image[0, 0, :3], [0.2] * 3, atol=0.01)
        np.testing.assert_allclose(k.layers[1].image[0, :, 0], [0, 0.25], atol=0.01)
        self.assertEqual((k.layers[1].uv, k.layers[1].blend), (1, model.LIGHT))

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
        self.assertEqual((layer[0], layer[1], layer[3]), (*s, "uv0", "1"))
        # a quarter turn of (0,0) about the middle, then a quarter of a second of scrolling
        np.testing.assert_allclose([float(x) for x in layer[4].split(",")], [1 + 0.1, 0 - 0.05], atol=1e-4)
        np.testing.assert_allclose([float(x) for x in layer[6].split(",")], [0.75, 0.875, 1, 1], atol=0.01)     # 0.5^2 on the gradient
        self.assertEqual(out.split(" | ")[2].split()[0], "uv2")                                                  # black: it has no texture of its own
        self.assertTrue(all(f"swtorfx/t/{x.split('swtorfx/t/')[1].split('.png')[0]}.png" in f for x in s.values()))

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
