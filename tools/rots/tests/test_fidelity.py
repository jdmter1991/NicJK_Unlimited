"""Anatomical checks using a synthetic two-frame shoulder and arm chain."""
from pathlib import Path
from types import SimpleNamespace
import sys
import unittest

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from rots_core import ja_fidelity as fit
from rots_core.ja_rest import HEAD_BONES


class ShoulderTest(unittest.TestCase):
    def solve(self, turn):
        joints = dict(thoracic=[0,0,-5], cervical=[0,0,0], cranium=[0,0,3])
        for name in HEAD_BONES:
            joints[name] = [0,0,3]
        for s, sign in zip("rl", (-1,1)):
            for name, pos in zip(("clavical","humerus","radius","hand"),
                                 ([0,0,-2],[6*sign,0,-2],[6*sign,0,-12],[6*sign,-8,-12])):
                joints[s+name] = pos
        num = {name:i for i,name in enumerate(joints)}
        def joint(name):
            return np.array(joints[name],float)
        rest = SimpleNamespace(source=num, carry={n:SimpleNamespace(point=joint(n)) for n in num})
        out = np.zeros((2,len(num),3,4))
        out[:,:,:,:3] = turn
        moves = out.copy()
        for name in ("rhumerus","rradius","rhand","lhumerus","lradius","lhand"):
            moves[:,num[name],:,3] = turn @ [0,0,-2]
        moves[:,num["cranium"],:,3] = turn @ [0,0,2]
        m = SimpleNamespace(rest=rest, humanoid=SimpleNamespace(number=num),
                            grip_fit=(1.,4.), given={}, grips={}, hilts={},
                            _turn=lambda moves,name: moves[:,num[name],:,:3],
                            source_fit={"r":np.array([[0,0,0],[0,0,2]]), "l":np.zeros((2,3))})
        for side in "rl":
            m.grips[side] = np.eye(3,4)
            m.hilts[side] = np.column_stack((np.eye(3),joint(side+"hand")))
        arms,_ = fit.fit(m,moves,{},out,joint)
        for bone in ("cranium","cervical",*HEAD_BONES):
            np.testing.assert_allclose(out[:,num[bone]],out[:,num["cranium"]])
            np.testing.assert_allclose(out[0,num[bone],:,:3],turn)
        for shoulder,elbow,wrist in arms.values():
            np.testing.assert_allclose(fit.length(elbow-shoulder),10.)
            np.testing.assert_allclose(fit.length(wrist-elbow),8.)
        return arms

    def test_raise_one_shoulder_in_chest_space(self):
        flat = self.solve(np.eye(3))
        turn = np.array([[1.,0,0],[0,0,-1],[0,1,0]])
        bent = self.solve(turn)
        for side in "rl":
            np.testing.assert_allclose(bent[side][0],flat[side][0]@turn.T,atol=1e-8)
        self.assertGreater(np.diff(flat["r"][0][:,2])[0],1.9)
        np.testing.assert_allclose(flat["l"][0][0],flat["l"][0][1])

    def test_compression_bends_the_spine_without_stretching_or_turning_the_face(self):
        names = ["pelvis","lower_lumbar","upper_lumbar","thoracic","cervical","cranium",*HEAD_BONES]
        num = {name:i for i,name in enumerate(names)}
        mover = SimpleNamespace(humanoid=SimpleNamespace(number=num),
                                source_fit={"fold":np.array([0.,.5,1.])})
        def joint(name):
            return np.array([0.,0.,5.*num[name]])
        out = np.broadcast_to(np.eye(3,4),(3,len(names),3,4)).copy()
        original = out.copy()
        fit.fold(mover, original, out, joint)
        np.testing.assert_allclose(out[0],original[0])
        last = np.zeros((3,3))
        for name in names[1:6]:
            pt = fit.point(out[:,num[name]],joint(name))
            np.testing.assert_allclose(fit.length(pt-last),5.)
            last = pt
        self.assertTrue(np.all(np.diff(last[:,2]) < 0))
        for bone in ["cranium",*HEAD_BONES]:
            np.testing.assert_allclose(out[:,num[bone],:,:3],original[:,num[bone],:,:3])
            np.testing.assert_allclose(out[:,num[bone]],out[:,num["cranium"]])
