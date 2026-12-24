"""The readers on made-up files (no game data)."""
import pathlib, sys, unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[2]))
from swtorfx import fxspec, nodexml, prt, resolve, vpath  # noqa: E402


def spec(body, codec="utf-16-le", bom=b""):
    t = ("<nodeWClasses><classes><class>_FxSpec</class></classes><marshalData><node id='0'>" + body +
         "</node></marshalData></nodeWClasses>")
    return bom + t.encode(codec)


def part(name, res, **kw):
    f = dict(_fxName=name, _fxResourceName=res, **kw)
    return "<e>" + "".join(f"<f name='{k}'>{v}</f>" for k, v in f.items()) + "</e>"


class Format(unittest.TestCase):
    def test_round_trip_keeps_space_order_and_repeats(self):
        for codec, bom in (("utf-16-le", b""), ("utf-16-le", b"\xff\xfe"), ("utf-8", b"\xef\xbb\xbf"), ("utf-8", b"")):
            d = spec("<f name='a'> x &amp; y </f><f name='a'></f><f name='b'><f name='c'>0</f></f>", codec, bom)
            fx = fxspec.FxSpec(d)
            self.assertEqual(fx.to_bytes(), d)
            self.assertEqual(fx.node.raw("a"), " x & y ")
            self.assertEqual(fx.node.repeated(), ["a"])

    def test_line_ends_and_outer_space_are_kept(self):
        d = b"\r\n" + spec("<f name='a'>x\r\n@trDuration=0.5\ny</f>\r\n", "utf-8") + b"\r\n"
        fx = fxspec.FxSpec(d)
        self.assertEqual(fx.to_bytes(), d)
        self.assertEqual(fx.node.raw("a"), "x\r\n@trDuration=0.5\ny")

    def test_engine_resources_are_not_missing_files(self):
        d = spec("<f name='_fxLightList'>" + part("l", "\\engine\\light.lit") + "</f>")
        c = resolve.closure("/x.fxspec", d, lambda p: None)
        self.assertEqual((c.missing, [e.rule for e in c.edges]), ({}, ["engine"]))

    def test_empty_absent_zero(self):
        n = fxspec.FxSpec(spec("<f name='e'></f><f name='z'>0</f>")).node
        self.assertEqual((n.raw("e"), n.raw("z"), n.raw("x")), ("", "0", None))

    def test_refuses_entities_depth_and_other_classes(self):
        bad = b"<!DOCTYPE a [<!ENTITY x SYSTEM 'file:///c:/x'>]><nodeWClasses>&x;</nodeWClasses>"
        deep = spec("<f name='a'>" * 40 + "</f>" * 40)
        other = spec("").decode("utf-16-le").replace("_FxSpec", "_Other").encode("utf-16-le")
        for d in (bad, deep, other, b"", b"<nodeWClasses>", spec("<f name='a'>")[:-7]):
            with self.assertRaises(nodexml.FormatError):
                fxspec.FxSpec(d)

    def test_values(self):
        self.assertEqual(fxspec.seconds("0:01:02.500"), 62.5)
        self.assertIsNone(fxspec.seconds(""))
        self.assertEqual(fxspec.vector("(1,-2.5,3e1)"), (1.0, -2.5, 30.0))
        self.assertIsNone(fxspec.boolean(""))

    def test_sloppy_values_of_the_source(self):
        for raw in ("1,2,3", "1 2 3", "((1,2,3))", "(1,2,3", "1,2,3)"):
            self.assertEqual(fxspec.vector(raw), (1.0, 2.0, 3.0), raw)
        self.assertIsNone(fxspec.vector("(1,2)"))
        for raw, s in (("0:00:120.000", 120), ("0:120:00.000", 7200), ("0:00:01.", 1), ("0:00:00.50000009", 0.5), ("00:00:1.000", 1)):
            self.assertEqual(fxspec.seconds(raw), s, raw)
        self.assertIsNone(fxspec.seconds("0:00"))

    def test_textures_and_sound_events(self):
        for raw in ("art\\x.psd", "/art/x.tga", "art/x", "art/X.dds", "art/x.tex"):
            self.assertEqual(vpath.texture(raw).path, "/art/x.dds")
        d = spec("<f name='_fx3DSoundList'>" + part("s", "Play_boom,Stop_boom") + "</f>")
        c = resolve.closure("/x.fxspec", d, lambda p: None)
        self.assertEqual((c.missing, {e.rule for e in c.edges}), ({}, {"sound-event"}))

    def test_paths_cannot_leave_the_archives(self):
        for p in ("../x.prt", "/art/../../x", "C:\\x.prt", "//server/share", "", "a\0b"):
            with self.assertRaises(vpath.PathError):
                vpath.canonical(p)
        self.assertEqual(vpath.canonical("\\resources\\Art\\FX\\A.dds"), "/art/fx/a.dds")

    def test_cycles_end_and_are_reported(self):
        files = {"/art/fx/particles/a.prt": b"Version=3\n[SETTINGS]\n  .ParticleType=BASIC_EMITTER\n  .EmitSpec=b.prt\n",
                 "/art/fx/particles/b.prt": b"Version=3\n[SETTINGS]\n  .ParticleType=BASIC_EMITTER\n  .EmitSpec=a.prt\n"}
        d = spec("<f name='_fxEmitterList'>" + part("p", "a.prt") + "</f>")
        c = resolve.closure("/x.fxspec", d, files.get)
        self.assertEqual(len(c.files), 3)
        self.assertEqual(len(c.cycles), 1)

    def test_prt_round_trip(self):
        d = b"!\r\n! Particle Specification\r\n!\r\nVersion=3\r\n[SETTINGS]\r\n  .Name=x \r\n  .Drag=\r\n"
        p = prt.Prt(d)
        self.assertEqual((p.to_bytes(), p.raw("Name"), p.raw("Drag"), p.raw("Motion")), (d, "x ", "", None))
        self.assertEqual(p.header["Version"], "3")


if __name__ == "__main__":
    unittest.main()
