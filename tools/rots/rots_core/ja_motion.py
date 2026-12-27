"""Audit or condition a JA animation suffix without picking replacement slots.

Angles use parent space. Step and change describe motion over 17 ms at
the configured JA frame intervals. They are for comparing takes, not
hard limits on every character. Root travel and the gameplay clock are
outside this module.
"""
import math
import numpy as np

from . import ghoul2, ja_blend
from .audit_md import frames
from .ja_rest import moved, shortest_turn, unit

TURN = 17.
ARMS = ("humerus", "radius", "hand")
LEGS = ("femurYZ", "tibia", "talus")
ROLL = ("humerusX", "radiusX", "femurX")


def norm(v):
    return np.linalg.norm(v, axis=-1)


def transpose(m):
    return np.swapaxes(m, -1, -2)


def angles(r):
    return np.degrees(norm(ja_blend.logs(r)))


def smoothstep(t):
    x = np.clip(t, 0., 1.)
    return (3. - 2. * x) * x * x


def intervals(frame_ms, count):
    dt = np.broadcast_to(np.asarray(frame_ms, float), (count - 1,))
    if np.any(~np.isfinite(dt)) or np.any(dt <= 0):
        raise ValueError("Frame times must be finite and positive")
    return dt


def motion(rotation, frame_ms):
    """Joint step and change, preserving signed velocity through a reversal."""
    dt = intervals(frame_ms, len(rotation))
    delta = np.degrees(ja_blend.logs(rotation[1:] @ transpose(rotation[:-1])))
    scale = (TURN / dt).reshape((-1,) + (1,) * (delta.ndim - 1))
    velocity = delta * scale
    change = np.diff(velocity, axis=0)
    mean = .5 * (dt[1:] + dt[:-1])
    return norm(velocity), norm(change) * (TURN / mean).reshape((-1,) + (1,) * (delta.ndim - 2))


def condition(r, frame_ms, speed, change, passes=96):
    """Limit isolated spikes using continuous quaternion signs and fixed ends.

    Parameters are degrees per 17 ms and degrees per (17 ms)^2. Only
    excess speed or curvature produces a correction. With fixed endpoints
    the requested speed may be impossible. Inspect the result after packing.
    """
    dt = intervals(frame_ms, len(r))
    if len(r) < 3:
        return r
    one = r.ndim == 3
    rotations = r[:, None] if one else r
    scale = (dt / TURN)[:, None]
    speed, change = [np.broadcast_to(v, (rotations.shape[1],)) for v in (speed, change)]
    if not all(np.isfinite(v).all() and np.min(v) > 0. for v in (speed, change)):
        raise ValueError("Expected finite positive motion limits")
    # Maximal chord on the quaternion sphere for the step budget. Cap it
    # at a half-turn, including for large gaps between widely spaced keys.
    limit = 2. * np.sin(.25 * np.radians(np.minimum(180., speed * scale)))
    bend = np.radians(change) * .25 * (scale[:-1] + scale[1:])
    q = ghoul2.quaternions(rotations)
    sign = np.where(np.sum(q[1:] * q[:-1], axis=-1) < 0., -1., 1.)
    q[1:] *= np.cumprod(sign, axis=0)[..., None]
    scale = scale[..., None]
    for i in range(passes):
        d = np.diff(q, axis=0)
        dv = np.diff(d / scale, axis=0)
        if i == 0 and np.all(norm(d) <= limit) and np.all(norm(dv) <= bend):
            return r
        fast = np.maximum(0., 1. - .92 * limit / np.maximum(norm(d), 1.e-12))
        sharp = np.maximum(0., 1. - .86 * bend / np.maximum(norm(dv), 1.e-12))
        if max(fast.max(), sharp.max()) < .001:
            break
        # Apply the pair correction symmetrically. Anchor both seam poses.
        step = .32 * d * fast[..., None]
        shift = step[1:] - step[:-1]
        shift += .185 * np.minimum(scale[1:], scale[:-1]) * dv * sharp[..., None]
        q[1:-1] = unit(q[1:-1] + shift)
    result = ghoul2._rotations(q)
    result[[0, -1]] = rotations[[0, -1]]
    return result[:, 0] if one else result


def joint_positions(local, points):
    return (local[..., :3] @ points[..., None])[..., 0] + local[..., 3]


def at_pivots(local, points, rotation):
    """Retain the original bind joint in its parent's coordinate frame."""
    return moved(rotation, points, joint_positions(local, points))


def knee(bones, rest, side):
    """Flexion and twist relative to the bind thigh and shin, in degrees."""
    a, b, c = [rest[side + suffix] for suffix in LEGS]
    down = np.array([0., 0., -1.])
    thigh = shortest_turn(b - a, down)
    shin = shortest_turn(c - b, down)
    rotation = thigh @ bones[side + "tibia"] @ shin.T
    flex = np.degrees(np.arccos(np.clip(rotation[:, 2, 2], -1., 1.)))
    hinge = ja_blend.turns_of(np.radians(flex)[:, None] * np.array([1., 0., 0.]))
    return flex, angles(rotation @ transpose(hinge)), thigh, shin


class Rig:
    """JA bind pivots and frame indices. Never infer pivots from a stock character."""

    def __init__(self, skeleton):
        self.sk = skeleton
        self.n = {name: i for i, name in enumerate(skeleton.names)}
        if len(self.n) != len(skeleton.names):
            raise ValueError("Duplicate bone name")
        self.points = skeleton.base[..., 3]
        self.rest = dict(zip(skeleton.names, self.points))
        for side in "rl":
            for limb, parent in ((ARMS, "thoracic"), (LEGS, "pelvis")):
                for suffix in limb:
                    bone = side + suffix
                    if bone not in self.n or skeleton.parents[self.n[bone]] != self.n.get(parent):
                        raise ValueError("Unexpected JA joint parent for " + bone)
                    parent = bone
            for suffix, parent in zip(ROLL, ("humerus", "radius", "femurYZ")):
                alias = side + suffix
                if alias not in self.n or skeleton.parents[self.n[alias]] != self.n[side + parent]:
                    raise ValueError("Unexpected JA helper " + alias)
                if self.n[alias] in skeleton.parents:
                    raise ValueError("Expected a terminal skin helper " + alias)

    def ids(self, group):
        return [self.n[side + name] for side in "rl" for name in group]

    def read(self, spec):
        first, count, _, fps = spec
        if first < 0 or count <= 0 or first + count > len(self.sk.packed) or not math.isfinite(fps) or not fps:
            raise ValueError("Invalid animation range or frame rate")
        return frames(spec), math.ceil(1000. / abs(fps))

    def _geometry(self, packed, dt, result):
        """Measure the displayed suffix at each key and the midpoint of each interval."""
        flags = [ghoul2.TURN_AT_JOINT if f & (ghoul2.TURN_AT_JOINT | ghoul2.TURN_FROM) else 0
                 for f in self.sk.flags]
        # The excerpt is already in playback order, starting at index zero.
        # Its original flags carry absolute offsets into the complete GLA.
        clip = ghoul2.SkeletonFile(self.sk.name, self.sk.names, self.sk.parents, self.sk.base,
                                    packed, self.sk.scale, flags)
        ages = np.repeat(intervals(dt, len(packed)) / 2., 2)
        time = np.r_[0., ages.cumsum()]
        names = [s + part for s in "rl" for part in ARMS + LEGS + ("hang_tag_bone",)
                 if s + part in self.n]
        frames = np.arange(len(time), dtype=float) / 2.
        body = ghoul2.sampled_pose(clip, frames, [self.n[k] for k in names])
        transforms = dict(zip(names, body.transpose(1, 0, 2, 3)))
        joints = {k: joint_positions(transforms[k], self.rest[k]) for k in names}

        def bend(name, a, b):
            theta = np.degrees(np.arctan2(norm(np.cross(a, b)), np.sum(a * b, axis=-1)))
            peak = int(theta.argmax())
            result[name].update(bend=float(theta[peak]), bend_ms=float(time[peak]))

        for s in "rl":
            for group in (ARMS, LEGS):
                root, mid, end = [s + suffix for suffix in group]
                upper, lower = joints[mid] - joints[root], joints[end] - joints[mid]
                bend(mid, upper, lower)
                for name, other, vector in ((root, mid, upper), (mid, end, lower)):
                    reference = norm(self.rest[other] - self.rest[name])
                    result[name]["length_error"] = float(np.max(np.abs(norm(vector) - reference)))
            fore, hand, tag = s + "radius", s + "hand", s + "hang_tag_bone"
            forward = transforms[hand][..., :3] @ (self.rest[hand] - self.rest[fore])
            bend(hand, joints[hand] - joints[fore], forward)
            if tag in transforms:
                relative = ghoul2.multiply(ghoul2.invert(transforms[hand]), transforms[tag])
                turn, _ = motion(relative[..., :3], ages)
                position = joint_positions(relative, self.rest[tag])
                drift = norm(np.diff(position, axis=0)) * (TURN / ages)
                result[hand].update(tag_step=float(turn.max(initial=0.)),
                                    tag_shift=float(drift.max(initial=0.)))

    def measure(self, packed, dt):
        result = {}
        local = ghoul2.unpack(packed)[..., :3]
        for group in (ARMS, LEGS, ROLL):
            ids = self.ids(group)
            v, dv = motion(local[:, ids], dt)
            for i, ident in enumerate(ids):
                bone = self.sk.names[ident]
                result[bone] = dict(step=float(v[:, i].max(initial=0.)),
                                    change=float(dv[:, i].max(initial=0.)),
                                    at=int(v[:, i].argmax() + 1) if len(v) else 0)
        poses = {name: local[:, i] for name, i in self.n.items()}
        for s in "rl":
            flex, twist, _, _ = knee(poses, self.rest, s)
            result[s + "tibia"].update(flex=float(flex.max()), twist=float(twist.max()))
        self._geometry(packed, dt, result)
        return result

    def _hands(self, packed, dt, side):
        # Remove axial jumps without moving the fingers or weapon. A wrist
        # counter-rotation compensates for the change higher up the chain.
        ids = [self.n[side + k] for k in ARMS]
        old = ghoul2.unpack(packed[:, ids])
        goal = condition(old[..., :3], dt, [22., 26., 29.], [7., 8., 9.])
        if np.array_equal(old[..., :3], goal):
            return
        shoulder, elbow, wrist = self.points[ids]
        upper, fore, hand = old.transpose(1, 0, 2, 3)
        lower = ghoul2.multiply(upper, fore)
        palm = ghoul2.multiply(lower, hand)
        a = joint_positions(upper, shoulder)
        b = joint_positions(lower, elbow)
        c = joint_positions(palm, wrist)
        # The target is a direction. The amount of roll is free.
        u = shortest_turn(goal[:, 0] @ (elbow - shoulder), b - a) @ goal[:, 0]
        v = u @ goal[:, 1]
        v = shortest_turn(v @ (wrist - elbow), c - b) @ v
        upper_out = ghoul2.pack(moved(u, shoulder, a))
        above = ghoul2.unpack(upper_out)
        fore_out = ghoul2.pack(ghoul2.multiply(ghoul2.invert(above), moved(v, elbow, b)))
        parent = ghoul2.multiply(above, ghoul2.unpack(fore_out))
        hand_out = ghoul2.pack(ghoul2.multiply(ghoul2.invert(parent), palm))
        proposal = np.stack((upper_out, fore_out, hand_out), axis=1)
        proposal[[0, -1]] = packed[[0, -1]][:, ids]
        after = ghoul2.unpack(proposal)
        parent = ghoul2.multiply(after[:, 0], after[:, 1])
        check = ghoul2.multiply(parent, after[:, 2])
        # Include quantization in the acceptance test. Do not trade a hilt
        # error or a larger wrist snap for a reduction at the elbow.
        if (norm(joint_positions(check, wrist) - c).max() > .045 or
                angles(check[..., :3] @ transpose(palm[..., :3])).max() > .06):
            return
        def worst(poses):
            steps, change = motion(poses[..., :3], dt)
            return np.concatenate([steps.max(0), change.max(0)])
        baseline, fitted = worst(old), worst(after)
        if np.all(fitted <= np.maximum(baseline + .4, [22., 26., 29., 7., 8., 9.])) and fitted.sum() < baseline.sum():
            # The stock JA weapon tag is a sibling of the hand. Some
            # custom rigs parent it to the hand. Preserve its world pose
            # in both layouts, including positional quantization.
            tag = self.n.get(side + "hang_tag_bone")
            if tag is not None and self.sk.parents[tag] == ids[1]:
                old_tag = ghoul2.multiply(lower, ghoul2.unpack(packed[:, tag]))
                tag_out = ghoul2.pack(ghoul2.multiply(ghoul2.invert(parent), old_tag))
                tag_out[[0, -1]] = packed[[0, -1], tag]
                checked = ghoul2.multiply(parent, ghoul2.unpack(tag_out))
                point = self.points[tag]
                if (norm(joint_positions(checked, point) - joint_positions(old_tag, point)).max() > .045 or
                        angles(checked[..., :3] @ transpose(old_tag[..., :3])).max() > .06):
                    return
                packed[:, tag] = tag_out
            elif tag is not None and self.sk.parents[tag] != ids[2]:
                raise ValueError("Unexpected weapon tag parent for " + side)
            packed[:, ids] = proposal

    def _air(self, packed, dt):
        # Only for a known airborne special. Preserve the takeoff and
        # landing and never turn a planted crouch into a jumping posture.
        clock = np.r_[0., np.cumsum(intervals(dt, len(packed)))]
        inside = smoothstep((clock - 20.) / 135.) * smoothstep((clock[-1] - clock - 20.) / 135.)
        for side in "rl":
            ids = [self.n[side + k] for k in LEGS]
            old = ghoul2.unpack(packed[:, ids])
            target = old[..., :3].copy()
            flex, twist, thigh, shin = knee({side + "tibia": target[:, 1]}, self.rest, side)
            foot = ja_blend.logs(target[:, 2])
            excess = np.maximum.reduce((smoothstep((flex - 133.) / 13.),
                                        smoothstep((twist - 11.) / 18.),
                                        smoothstep((np.degrees(norm(foot)) - 63.) / 16.)))
            if np.any(excess):
                hinge = np.radians(np.clip(flex, 4., 137.))[:, None] * np.array([1., 0., 0.])
                shin_goal = thigh.T @ ja_blend.turns_of(hinge) @ shin
                ankle_goal = ja_blend.turns_of(np.clip(foot, np.radians([-42., -17., -23.]),
                                                       np.radians([53., 17., 23.])))
                for i, wanted in ((1, shin_goal), (2, ankle_goal)):
                    delta = ja_blend.logs(wanted @ transpose(target[:, i]))
                    target[:, i] = ja_blend.turns_of(delta * (inside * excess)[:, None]) @ target[:, i]
            target = condition(target, dt, [18., 19., 18.], [5.8, 6.6, 6.1], 144)
            if np.array_equal(target, old[..., :3]):
                continue
            proposed = ghoul2.pack(at_pivots(old, self.points[ids], target))
            keep = inside == 0.
            proposed[keep] = packed[keep][:, ids]
            candidate = ghoul2.unpack(proposed)
            after_flex, after_twist, _, _ = knee({side + "tibia": candidate[:, 1, :, :3]}, self.rest, side)
            before = motion(old[..., :3], dt)
            after = motion(candidate[..., :3], dt)
            if (after_twist.max() <= max(15., twist.max() + .5) and
                    after_flex.max() <= max(138., flex.max() + .5) and
                    all(new.max() <= max(20., initial.max() + .5) for new, initial in zip(after, before))):
                packed[:, ids] = proposed

    def improve(self, original, dt, *, arms=False, airborne=False):
        """Return new packed rows for one explicit selection, never an entire base GLA."""
        out = original.copy()
        if len(out) < 4:
            return out
        if arms:
            for side in "rl":
                self._hands(out, dt, side)
        if airborne:
            self._air(out, dt)
        helpers = (ROLL[:2] if arms else ()) + (ROLL[2:] if airborne else ())
        if helpers:
            ids = self.ids(helpers)
            old = ghoul2.unpack(out[:, ids])
            turned = condition(old[..., :3], dt, 8., 2.9)
            if not np.array_equal(turned, old[..., :3]):
                out[:, ids] = ghoul2.pack(at_pivots(old, self.points[ids], turned))
        out[[0, -1]] = original[[0, -1]]
        return out
