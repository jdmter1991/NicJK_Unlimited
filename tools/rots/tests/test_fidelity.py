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
    def test_refine_locked_grips(self):
        # Near extension, a nearly vertical grapple and a regular guard.
        zero = np.zeros((3, 3))
        up = zero.copy()
        up[:, 2] = 1.
        right = np.array([[19.45,0.,0.], [0.,0.,16.8], [16.,0.,0.]])
        left = np.array([[16.,0.,0.]]*3)
        anchors = {"r": (zero, zero, right.copy()), "l": (zero, zero, left.copy())}
        target = np.array([[19.99,0.,0.], [0.,0.,16.], [16.,0.,0.]])
        arms = {"r": (zero, zero, target, 10., 10.), "l": (zero, zero, left, 10., 10.)}
        r, l = fit.refine_reach(anchors, arms, up)
        np.testing.assert_array_equal(anchors["r"][2], right)
        np.testing.assert_array_equal(anchors["l"][2], left)
        np.testing.assert_allclose(r[:, 2], l[:, 2], atol=1e-8)
        np.testing.assert_allclose([r[-1], l[-1]], 0., atol=1e-8)

        def flex(x):
            return 2.*np.degrees(np.arccos(np.linalg.norm(x, axis=1)/20.))
        for goal, delta, reference in [(right, r, target), (left, l, left)]:
            self.assertLess(abs(flex(goal-delta)-flex(reference)).max(), 6.)
            self.assertLessEqual(abs(delta[:, 2]).max(), .60)
            self.assertLessEqual(np.linalg.norm(delta[:, :2], axis=1).max(), 1.45)

    def test_emitter_alignment_keeps_pivot(self):
        weapon = np.array([[[0., -1., 0., 4.], [1., 0., 0., -6.], [0., 0., 1., 3.]]])
        axis = np.array([.008, -.005, 1.])
        axis /= np.linalg.norm(axis)
        result = fit.calibrate_emitter(weapon, axis)
        np.testing.assert_allclose(result[..., :3] @ axis, weapon[..., 2], atol=1e-8)
        np.testing.assert_array_equal(result[..., 3], weapon[..., 3])
        np.testing.assert_allclose(np.linalg.det(result[..., :3]), 1.)
        with self.assertRaises(ValueError):
            fit.calibrate_emitter(weapon, np.zeros(3))

    def test_parallel_reach_is_bounded(self):
        zero = np.zeros((3, 3))
        up = zero.copy()
        up[:, 2] = 1.
        anchors = {s: (zero, zero, 19.99*up) for s in "rl"}
        arms = {s: (zero, zero, 19.*up, 10., 10.) for s in "rl"}
        shift = fit.balance_reach(anchors, arms, up)
        self.assertTrue(np.all(np.isfinite(shift)))
        self.assertLessEqual(np.linalg.norm(shift, axis=1).max(), .700001)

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

    def test_fixed_grip_and_height_bounds_through_extension(self):
        frames = 81
        angles = np.linspace(-1.3,1.3,frames)
        up = np.tile([0.,0.,1.],(frames,1))
        base = np.zeros_like(up)
        elbow = base + [10.,0.,0.]
        wrist = elbow + 8*np.column_stack((np.cos(angles),np.sin(angles),angles*0))
        hand = wrist.copy()
        hand[:,0] -= .6
        hand[:,2] = .25
        arm = (base,elbow,wrist,10.,8.)
        lift = np.linspace(-.3,.3,frames)[:,None]
        shoulder,hinge = fit.align_elbow(arm,hand,up,lift)
        np.testing.assert_allclose(fit.length(hinge-shoulder),10.,atol=1.e-6)
        np.testing.assert_allclose(fit.length(hand-hinge),8.,atol=1.e-6)
        self.assertTrue(np.all(abs(lift[:,0]-shoulder[:,2])<=abs(lift[:,0])+1.e-8))
        self.assertLess(float(fit.length(shoulder).max()),1.46)
        before = abs(fit.length(hand-base)-fit.length(wrist-base))
        after = abs(fit.length(hand-shoulder)-fit.length(wrist-base))
        self.assertLess(after.mean(),.2*before.mean())
        self.assertTrue(np.isfinite(hinge).all())

    def test_vertical_reach_keeps_exact_endpoints(self):
        up = np.array([[0.,0.,1.]])
        arm = (up*0., up*10., up*18., 10., 8.)
        shoulder,hinge = fit.align_elbow(arm,up*18.,up,np.zeros((1,1)))
        np.testing.assert_allclose(shoulder,up*0.)
        np.testing.assert_allclose(hinge,up*10.,atol=1.e-6)

    def test_cloak_filter_checks_body_motion_and_preserves_playable_clips(self):
        names = [k+"_"+s+"_g" for s in "RL"
                 for k in ("shoulder","elbow","wrist","hip","knee","ankle")]
        names.extend(["neck_g","head_g","spine3_g","cape"])
        bind = np.zeros((len(names),3))
        m = np.broadcast_to(np.eye(3,4),(3,len(names),3,4)).copy()
        m[:,:,:,3] = [0.,1.,-38.]
        m[1,-1,0,3] += 5.
        row = dict(folder="cloak", clip="rv_anakin_guard_ck")
        self.assertTrue(fit.cloak_only(row,names,bind,m))
        self.assertFalse(fit.cloak_only(dict(row,folder="anakin"),names,bind,m))
        m[1,1,1,3] += .2
        self.assertFalse(fit.cloak_only(row,names,bind,m))
        self.assertFalse(fit.cloak_only(dict(row,clip="vader_atk_valor_ck"),names,bind,m))
