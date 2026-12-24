"""The user's private DarkForceBlastProjectile.fxspec: every observation of the brief, against parsed data.

SWTORFX_FIXTURE names the private folder (the .fxspec and deps/). Without it these tests are skipped: the file is game
data and is not part of this repository.
"""
import hashlib, os, pathlib, sys, unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[2]))
from swtorfx import fxspec, nodexml, resolve, vpath  # noqa: E402

DIR = os.environ.get("SWTORFX_FIXTURE", "")
FILE = pathlib.Path(DIR) / "DarkForceBlastProjectile.fxspec"
SHA = "69005aa86abb931f6176e6596f5d2617ed4774f0219ad162f22819ad8635cfe8"
MASTER = "si_ball_lightning_projectile_01"
CORE = "\\art\\fx\\particles\\cine_vfx_dark_force_projectile_missile.prt"


@unittest.skipUnless(DIR and FILE.is_file(), "set SWTORFX_FIXTURE to the private fixture folder")
class Fixture(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.data = FILE.read_bytes()
        cls.fx = fxspec.FxSpec(cls.data, "/private/darkforceblastprojectile.fxspec")

    def test_bytes_and_encoding(self):
        self.assertEqual(len(self.data), 17476)
        self.assertEqual(hashlib.sha256(self.data).hexdigest(), SHA)
        self.assertEqual((self.fx.encoding.codec, self.fx.encoding.bom), ("utf-16-le", b""))
        self.assertEqual(self.fx.to_bytes(), self.data)

    def test_document(self):
        self.assertEqual(self.fx.root.tag, "nodeWClasses")
        self.assertEqual(self.fx.classes, ["_FxSpec"])
        self.assertEqual(self.fx.node_id, "0")

    def test_identity_fields_are_weak(self):
        self.assertEqual(self.fx.display_name, "fx_asa_dg_forceleech_leeching")
        self.assertEqual(self.fx.spec_key, "0")
        self.assertEqual(self.fx.spec_name, "")                         # empty, not absent
        self.assertIsNone(self.fx.node.raw("NoSuchField"))
        codes = {d.code for d in self.fx.diagnostics()}
        self.assertLessEqual({"no-identity-key", "display-name-differs"}, codes)

    def test_master_group(self):
        m = self.fx.master
        self.assertEqual(m.name, MASTER)
        self.assertEqual(m.start_ref, "NewFxGroup")
        self.assertEqual(m.stop_ref, "Testing FX ")                     # with its trailing space
        self.assertEqual(m.control_script, "testingSkippyOKtodelete")
        ext = {(d.where, d.value) for d in self.fx.diagnostics() if d.code == "external-or-stale-ref"}
        self.assertEqual(ext, {("_fxMasterGroup/_fxStartFxName", "NewFxGroup"),
                               ("_fxMasterGroup/_fxStopFxName", "Testing FX ")})
        self.assertIn("control-script-not-run", {d.code for d in self.fx.diagnostics()})

    def test_group(self):
        self.assertEqual([g.name for g in self.fx.groups], ["projectile"])
        g = self.fx.groups[0]
        self.assertEqual((g.start_ref, g.stop_ref), (MASTER, MASTER))
        self.assertEqual(g.timer_type, "NEVERFIRE")
        self.assertEqual(g.raw("_fxFireRate"), "0:00:10.000")
        self.assertEqual(g.fire_rate, 10.0)
        self.assertIn("_fxList[0]/_fxFireRate",
                      {d.where for d in self.fx.diagnostics() if d.code == "fire-rate-unused"})

    def test_emitters(self):
        e = self.fx.emitters
        self.assertEqual([x.name for x in e],
                         ["dum_loc", "si_ball_lightning_projectile_core", "si_ball_lightning_proj_trail"])
        for x in e:
            self.assertIs(x.critical, True)
            self.assertEqual(x.owner, "projectile")
            self.assertEqual((x.when_start, x.when_stop, x.how_stop), ("ONFXSTART", "ONFXSTOP", "NORMAL"))
            self.assertEqual((x.start_delay, x.stop_delay, x.speed), (0.0, 0.0, 0.0))
            self.assertIs(x.attach_relative, False)
            self.assertEqual(x.scale, (1.0, 1.0, 1.0))
            self.assertEqual(x.stop_ref, "projectile")
        dum, core, trail = e
        self.assertEqual((dum.attach_to, dum.raw("_fxAttachBone"), dum.start_ref), ("CASTER", "", "projectile"))
        self.assertEqual(dum.resource, "fxtemplate_dummy_point.prt")
        for x in (core, trail):
            self.assertEqual((x.attach_to, x.attach_bone, x.start_ref), ("dum_loc", "vfx_hand_right", "dum_loc"))
        self.assertEqual(core.resource, CORE)
        self.assertEqual(trail.resource, CORE.replace("missile.prt", "missile_trail.prt"))

    def test_other_lists_are_present_and_empty(self):
        for name in ("_fxLightningList", "_fxZapList", "_fxSoundList", "_fx3DSoundList", "_fxModelList",
                     "_fxProjectorList", "_fxLightList", "_fxTransformerList", "_fxTransformArcList",
                     "_fxModelFaderList", "_fxAttacherList"):
            self.assertIsNotNone(self.fx.node.field(name), name)
            self.assertEqual(self.fx.lists[name], [], name)
        self.assertEqual(len(list(self.fx.parts())), 3)

    def test_paths(self):
        self.assertEqual(vpath.particle(CORE).path, "/art/fx/particles/cine_vfx_dark_force_projectile_missile.prt")
        bare = vpath.particle("fxtemplate_dummy_point.prt")
        self.assertEqual((bare.path, bare.rule), ("/art/fx/particles/fxtemplate_dummy_point.prt", "bare-particle"))

    def _reader(self):
        deps = pathlib.Path(DIR) / "deps"
        if not deps.is_dir():
            self.skipTest("no deps folder")
        def read(path):
            p = deps / path.strip("/").replace("/", "__")
            return p.read_bytes() if p.is_file() else None
        return read

    def test_dependencies(self):
        c = resolve.closure(self.fx.path, self.data, self._reader())
        self.assertEqual((c.missing, c.bad, c.unfollowed, c.cycles), ({}, {}, [], []))
        self.assertTrue(c.complete)
        self.assertEqual(sorted(f.kind for f in c.files.values()), ["dds", "fxspec"] + ["prt"] * 5)

    def test_missing_dependency_is_reported_with_its_chain(self):
        real = self._reader()
        gone = "/art/fx/particles/cine_vfx_dark_force_projectile_missile_p.prt"
        c = resolve.closure(self.fx.path, self.data, lambda p: None if p == gone else real(p))
        self.assertFalse(c.complete)
        self.assertEqual(c.missing[gone], [self.fx.path, vpath.particle(CORE).path, gone])


if __name__ == "__main__":
    unittest.main()
