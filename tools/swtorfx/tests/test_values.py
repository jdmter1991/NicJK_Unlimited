import pathlib, sys, unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[2]))
from swtorfx.values import ValueSyntax, parse, shape  # noqa: E402


class Values(unittest.TestCase):
    def test_forms(self):
        self.assertEqual(parse("0.0078125"), ("num", 0.0078125))
        self.assertIsNone(parse("  "))
        self.assertEqual(parse("<-180,180,90,0>"), ("rand", (-180.0, 180.0, 90.0, 0.0)))
        self.assertEqual(shape(parse("(<-0.2,0.2,2,0>,<-0.2,0.6,6,-0.5>,1)")), "vec(rand4,rand4,num)")
        c = parse("[0:#1,1,1,0.5:O][0.75:#1,1,1,0.5:L][1:#1,1,1,0:L]O")
        self.assertEqual((c[1], c[3], [k[2] for k in c[2]]), (None, "O", ["O", "L", "L"]))
        self.assertEqual(c[2][1], (0.75, ("color", (1.0, 1.0, 1.0, 0.5)), "L"))
        self.assertEqual(parse("2[0:1:L][1:0:L]O;3")[1::2], (2.0, "O;3"))

    def test_rare_forms(self):
        self.assertEqual(parse("~SINE(min=0.8,max=1.2,off=0,amp=1,frq=1,cyc=2,pha=0)")[1][1], ("max", 1.2))
        self.assertEqual(parse("P(1)<0,1,X(1),Y(1),Z(1),0>"), ("pick", 1.0, (0.0, 1.0, ("X", 1.0), ("Y", 1.0), ("Z", 1.0), 0.0)))
        self.assertEqual(parse("#<0.5,1,0.5,0>,0,0,1")[1][0], ("rand", (0.5, 1.0, 0.5, 0.0)))

    def test_errors_are_reported(self):
        for s in ("abc", "(1,2", "<1,2", "[0:1]O", "1 2", "[0:1:L]O!", "((((((((1))))))))"):
            with self.assertRaises(ValueSyntax, msg=s):
                parse(s)


if __name__ == "__main__":
    unittest.main()
