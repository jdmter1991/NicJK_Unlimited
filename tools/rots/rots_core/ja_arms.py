"""Arm and grip constraints for new selective JA exports.

Source rotations already include the bind calibration in ja_rest.  Source
translation is useful for detecting contact, but does not locate a target
joint.  Preserve the intended elbow plane, not the length of the source arm.
"""
import numpy as np

from . import ghoul2
from .ja_rest import moved


def point(transform, p):
    return transform[..., :3] @ p + transform[..., 3]


def length(vector):
    return np.linalg.norm(vector, axis=-1, keepdims=True)


def safe_unit(vector):
    return vector / np.maximum(length(vector), 1e-10)


def calibrate(file, entries, hilts):
    """Measure hand placement on a held JA hilt from stock medium slashes."""
    n = {name:i for i,name in enumerate(file.names)}
    samples = []
    for key in ("BOTH_A2_T__B_", "BOTH_A2_TL_BR", "BOTH_A2_TR_BL", "BOTH_A2_BR_TL", "BOTH_A2_BL_TR"):
        start,count = entries[key][:2]
        frames = file.final(slice(start,start+count))
        bolt = ghoul2.multiply(frames[:,n["rhang_tag_bone"]],hilts["r"][None])
        hands = [point(frames[:,n[s+"hand"]],hilts[s][:,3]) for s in "rl"]
        offsets = [hand-bolt[...,3] for hand in hands]
        values = [np.sum(delta*bolt[...,2],axis=1) for delta in offsets]
        # Include only a supporting hand behind the primary on the same axis.
        close = length(offsets[1]-values[1][:,None]*bolt[...,2])[:,0]
        used = (values[1]<values[0]) & (close < np.linalg.norm(hilts["l"][:,3]-file.base[n["lhand"],:,3]))
        samples.extend(np.column_stack([-values[0],values[0]-values[1]])[used])
    if not samples:
        raise ValueError("No stock two-hand samples")
    primary, spacing = np.median(samples,axis=0)
    return float(primary),float(spacing)


def elbow_at(shoulder, wrist, hint, a, b):
    """Two rigid segments. When straight, use the nearest stable pole in time."""
    offset = wrist-shoulder
    along = safe_unit(offset)
    distance = length(offset)
    proj = (distance**2 + a*a-b*b)/(2*np.maximum(distance,1e-10))
    pole = hint-shoulder
    pole -= np.sum(pole*along,axis=1,keepdims=True)*along
    weak = length(pole)[:,0]<1e-6
    if weak.any():
        good = np.flatnonzero(~weak)
        if len(good):
            nearest = np.argmin(np.abs(good[None]-np.flatnonzero(weak)[:,None]),axis=1)
            pole[weak] = pole[good[nearest]]
            pole -= np.sum(pole*along,axis=1,keepdims=True)*along
        weak = length(pole)[:,0]<1e-6
        if weak.any():
            axis = np.eye(3)[np.argmin(np.abs(along[weak]),axis=1)]
            pole[weak] = np.cross(along[weak],axis)
    return shoulder+proj*along+np.sqrt(np.maximum(a*a-proj**2,0))*safe_unit(pole)


def project(arm, where, limit=None):
    """Do not stretch or invert a chain to reach a grip outside its workspace."""
    shoulder, elbow, wrist, a, b = arm
    vec = where-shoulder
    vec = np.where(length(vec) < 1e-9,wrist-shoulder,vec)
    projected = safe_unit(vec) * np.clip(length(vec), abs(a-b)+1e-6, a+b-1e-6)
    if limit is not None:
        if np.shape(limit) != (len(where), 1) or not np.isfinite(limit).all():
            raise ValueError("Invalid arm reach limits")
        furthest = np.maximum(abs(a-b)+1e-6, limit)
        projected *= np.minimum(1., furthest / np.maximum(length(projected), 1e-10))
    return shoulder + projected


def support_weight(left, primary, axis, spacing, radius):
    """Confidence from source palm positions. A released hand stays independent."""
    rel = left-primary
    along = np.sum(axis*rel,axis=1,keepdims=True)
    radial = length(rel-axis*along)
    error = np.maximum(radial, np.abs(along+spacing))
    fraction = np.clip((radius-error)/(radius*.5),0,1)
    return fraction*fraction*(3-2*fraction)


def fit(mover, seen, weapons, out, joint):
    """Return rigid target joints and hand-attached weapon matrices."""
    rest, number = mover.rest, mover.humanoid.number
    primary, spacing = mover.grip_fit
    arms, grip, source, hilt = {}, {}, {}, {}
    for side in "rl":
        neck, upper, lower, hand = [side+s for s in ("clavical","humerus","radius","hand")]
        anchor = point(out[:,number["thoracic"]],joint(neck))
        clavicle = moved(mover._turn(seen,neck),joint(neck),anchor)
        out[:,number[neck]] = clavicle
        shoulder = point(clavicle,joint(upper))
        # Calibrated rotation and the JA bind offsets supply the two vectors.
        first, second = joint(lower)-joint(upper),joint(hand)-joint(lower)
        elbow = shoulder + mover._turn(seen,upper) @ first
        wrist = elbow + mover._turn(seen,lower) @ second
        arms[side]=(shoulder,elbow,wrist,np.linalg.norm(first),np.linalg.norm(second))
        palm = mover.hilts[side][:,3]-joint(hand)
        grip[side] = mover._turn(seen,hand) @ palm
        src = seen[:,rest.source[hand]]
        source[side] = point(src,rest.carry[hand].point)+grip[side]
        # Use the actual weapon's orientation even when it twists within the palm.
        hilt[side] = (weapons[side].copy() if side in weapons else ghoul2.multiply(src,mover.grips[side][None]))

    goals = {s:arms[s][2] for s in "rl"}
    axis = hilt["r"][...,2]
    weight = np.zeros((len(seen),1))
    if "l" not in weapons:
        radius = np.linalg.norm(mover.hilts["l"][:,3]-joint("lhand"))
        weight = support_weight(source["l"],source["r"],axis,spacing,radius)
        if weight.any():
            # The wrists are separated by a known vector while both hands hold
            # one hilt. Fit the common handle to both arms, then solve elbows.
            gap = grip["r"]-spacing*axis-grip["l"]
            right = (goals["r"]+goals["l"]-gap)*.5
            for _ in range(12):
                right = project(arms["r"],project(arms["l"],right+gap)-gap)
                if length(right+gap-project(arms["l"],right+gap)).max()<1e-5:
                    break
            for side, target in (("r",right),("l",right+gap)):
                goals[side]=project(arms[side],goals[side]+weight*(target-goals[side]))

    mover.support = weight[:,0]
    anchors = {}
    for side in "rl":
        shoulder,elbow,wrist,a,b=arms[side]
        constrained=goals[side]
        hinge=elbow_at(shoulder,constrained,elbow,a,b)
        anchors[side]=(shoulder,hinge,constrained)
        mover.given[side]=0.0
        # The same correction follows the saber attachment, never the source
        # wrist translation. Keep JA's offset between palm and hilt origin.
        hilt[side][...,3]=constrained+grip[side]+primary*hilt[side][...,2]
    return anchors,hilt
