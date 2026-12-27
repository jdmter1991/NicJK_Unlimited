"""Verify the offline pose sampler against fractional Ghoul2 poses."""
from contextlib import redirect_stdout
import io
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import export_packed
from rots_core import ghoul2, ja_emitter

NODE = shutil.which("node")
MODULE = Path(__file__).resolve().parents[1] / "rots_core" / "web" / "packed.mjs"
TEST = """
import {inflateSync} from "node:zlib";
import {readFileSync} from "node:fs";
import {pathToFileURL} from "node:url";
const {poseAt, unpackPlanes, surfaceAt, joinTracks} = await import(pathToFileURL(process.argv[1]));
const {bank, hand, sample} = JSON.parse(readFileSync(0,'utf-8'));
bank.words = unpackPlanes(inflateSync(Buffer.from(bank.data,'base64')),bank.frames,bank.links.length);
const result = sample.map(f => {
    const m = poseAt(bank, 'test', f);
    return [[...m],surfaceAt(m,hand)];
});
// Cross the phase split using the original forward and reverse order.
// The second group shares an endpoint and must end one interval sooner.
const track = (slot, count) => ({bank,slot,count,interval:17,ms:17*count});
const half=bank.frames/2, rev=bank.keys.test[3];
bank.keys.before=[rev ? half : 0,half,17,rev];
bank.keys.after=[rev ? 0 : half,half,17,rev];
bank.keys.shared=[rev ? 0 : half-1,half+1,17,rev];
const before=track('before',half);
const split=joinTracks([before,track('after',half)],()=>true);
const matched=joinTracks([before,track('shared',half+1)]);
const separate=joinTracks([before,track('after',half)]);
if (split[0].ms!==17*half || split[0].next!=='after' || split[1].trailStart!==0 ||
    matched[0].ms!==17*(half-1) || matched[0].next || matched[1].trailStart!==0 ||
    separate[0].ms!==17*half || separate[0].next || separate[1].trailStart!==17*half ||
    before.ms!==17*half) throw Error('Wrong sequence duration');
for (const part of [0,.125,.25,.5,.75,.875,1]) {
  const pos=half-1+part;
  const x=poseAt(bank,'before',pos,split[0].next),y=poseAt(bank,'test',pos);
  if(x.some((v,i)=>Math.abs(v-y[i])>1e-10)) throw Error('Discontinuous boundary');
}
const invalid = [
    () => unpackPlanes([],1,1),
    () => poseAt(bank,'missing',0),
    () => poseAt(bank,'test',NaN),
    () => poseAt({...bank,links:[-1,2,1]},'test',0)
];
if (invalid.some(f => {try { f(); return true; } catch { return false; }})) {
    throw Error('Bad descriptor accepted');
}
process.stdout.write(JSON.stringify(result));
"""


class PackedExport(unittest.TestCase):
    def setUp(self):
        self.rest = np.tile(np.eye(3, 4), (2, 1, 1))
        self.model = ghoul2.SkeletonFile("example", ["root", "tag"], [-1, 0],
                                         self.rest, ghoul2.pack(np.tile(self.rest, (6, 1, 1, 1))),
                                         flags=[ghoul2.joint_suffix(0, 3)] * 2)
        self.cfg = dict(A=(0, 3, -1, 30), Back=(0, 3, -1, -60), B=(3, 3, -1, 60))

    def test_spans_and_aliases(self):
        result = export_packed.bank(self.model, self.cfg, ["Back", "A", "A"])
        self.assertEqual(result["keys"], dict(A=[0, 3, 34, 0], Back=[0, 3, 17, 1]))
        self.assertEqual(result["frames"], 3)
        self.assertFalse(result["joint"])
        self.assertTrue(export_packed.bank(self.model, self.cfg, ["B"])["joint"])
        with self.assertRaisesRegex(ValueError, "separate banks"):
            export_packed.bank(self.model, self.cfg, ["A", "B"])

    def test_mixed_and_invalid(self):
        for spec in [(1, 4, 0, 60), (4, 3, 0, 60), (-1, 1, 0, 60),
                     (1, 1, 0, 0), (1, 0, 0, 60), (1, 2, 0, float("nan"))]:
            with self.subTest(spec=spec), self.assertRaises(ValueError):
                export_packed.bank(self.model, {"bad": spec}, ["bad"])
        self.model.flags[0] = 0
        for keys in ([], ["B"], ["unknown"]):
            with self.subTest(keys=keys), self.assertRaises(ValueError):
                export_packed.bank(self.model, self.cfg, keys)

    def test_roundtrip(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            (folder / "_humanoid.gla").write_bytes(self.model.write())
            (folder / "animation.cfg").write_text("B 3 3 -1 60\n", encoding="ascii")
            path = folder / "inspect.json"
            args = [str(folder), str(path), "B"]
            with redirect_stdout(io.StringIO()):
                export_packed.main(args)
            expected = export_packed.bank(self.model, self.cfg, ["B"])
            self.assertEqual(json.loads(path.read_text(encoding="ascii")), expected)
            with self.assertRaises(FileExistsError):
                export_packed.main(args)


@unittest.skipUnless(NODE, "Node.js is required for the local viewer")
class PackedPlayback(unittest.TestCase):
    def compare(self, joint, reverse=False, parents=(-1, 0, 1)):
        rng = np.random.default_rng(413)
        angles = np.radians([0, .04, 90, 179.78, -179.9, -74, 30, 180])[:, None, None] / 2
        axes = rng.normal(size=(len(angles), 3, 3))
        axes /= np.linalg.norm(axes, axis=-1, keepdims=True)
        q = np.concatenate([np.broadcast_to(np.cos(angles), axes[..., :1].shape),
                            axes * np.sin(angles)], -1)
        raw = np.concatenate([ghoul2._rotations(q), rng.normal(size=(len(q), 3, 3, 1))], -1)
        keys = ghoul2.pack(raw)
        rest = np.tile(np.eye(3, 4), (3, 1, 1))
        rest[:, :, 3] = [[0, 0, 0], [1, 3, 5], [-2, 8, 4]]
        model = ghoul2.SkeletonFile("example", ["root", "wrist", "tag"], parents,
                                    rest, keys, flags=[ghoul2.TURN_AT_JOINT if joint else 0] * 3)
        cfg = {"test": (0, len(keys), -1, -60 if reverse else 60)}
        sample = np.arange(0, len(keys)-1+.125, .125)
        points = np.array([[1., 0, 0], [1., 1, 0], [.05, 0., 0]])
        data = dict(sample=sample.tolist(), hand=[2, points.tolist()],
                    bank=export_packed.bank(model, cfg, cfg))
        expected = ghoul2.sampled_pose(model, sample[::-1] if reverse else sample)
        grip = ja_emitter.surface(expected[:, 2], points)
        result = subprocess.run([NODE, "--input-type=module", "-e", TEST, str(MODULE)],
                                input=json.dumps(data), text=True, capture_output=True,
                                timeout=45)
        self.assertEqual(result.returncode, 0, result.stderr)
        bones, tags = zip(*json.loads(result.stdout))
        np.testing.assert_allclose(np.reshape(bones, expected.shape), expected, atol=1e-8)
        np.testing.assert_allclose(np.reshape(tags, grip.shape), grip, atol=1e-8)

    def test_ja(self):
        self.compare(False)

    def test_late_parent(self):
        self.compare(True, parents=(1, -1, 0))

    def test_reverse(self):
        self.compare(False, True)

    def test_appended(self):
        self.compare(True)


if __name__ == "__main__":
    unittest.main()
