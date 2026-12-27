"""Source-relative arm fitting for full-length JA retargets.

Fit the shoulder and elbow to the original skeleton before solving the grip.
The clavicle is shorter on JA. Share its reach difference between the collar
and shoulder, retaining rigid upper and lower arm lengths.
"""
import numpy as np
from . import ghoul2
from .ja_arms import length, safe_unit, point, elbow_at, project, support_weight
from .ja_rest import HEAD_BONES, moved, shortest_turn


def limit(delta, amount):
    return delta * np.minimum(1., amount / np.maximum(length(delta), 1e-8))


def fold(mover, moves, out, joint):
    """Replace axial spine collapse with a bounded forward curl on JA."""
    number = mover.humanoid.number
    amount = mover.source_fit.get("fold")
    if amount is None or not amount.any():
        return
    parent = "pelvis"
    for bone, degrees in (("lower_lumbar", 47.), ("upper_lumbar", 88.),
                          ("thoracic", 108.), ("cervical", 0.)):
        angle = np.radians(degrees)*amount
        c,s = np.cos(angle),np.sin(angle)
        pitch = np.broadcast_to(np.eye(3),(len(moves),3,3)).copy()
        pitch[:,1,1] = pitch[:,2,2] = c
        pitch[:,2,1],pitch[:,1,2] = s,-s
        pos = point(out[:,number[parent]],joint(bone))
        rot = out[:,number[bone],:,:3] @ pitch
        out[:,number[bone]] = moved(rot,joint(bone),pos)
        parent = bone
    pos = point(out[:,number[parent]],joint("cranium"))
    out[:,number["cranium"]] = moved(out[:,number["cranium"],:,:3],joint("cranium"),pos)
    for bone in HEAD_BONES:
        out[:,number[bone]] = out[:,number["cranium"]]


def align_elbow(arm, hand, up, lift, settle=0.):
    """Match native flexion after the hand and two-hand grip are fixed."""
    shoulder, elbow, wrist, a, b = arm
    def constrain(v):
        # Only use vertical travel that reduces the native shrug error.
        z = np.sum(v*up,axis=1,keepdims=True)
        allowed = np.clip(z, np.minimum(0.,lift), np.maximum(0.,lift))
        allowed += settle*(lift-allowed)
        return limit(v+(allowed-z)*up, 1.45)

    # The shoulder-to-hand span determines elbow flexion. Start by sharing
    # the endpoint correction and refine the span along the available axes.
    preferred = length(wrist-shoulder)
    slide = constrain((hand-wrist)*.58)
    for _ in range(4):
        axis = hand-shoulder-slide
        unit = safe_unit(axis)
        err = length(axis)-preferred
        z = np.sum(unit*up,axis=1,keepdims=True)
        used = np.sum(slide*up,axis=1,keepdims=True)
        room = np.where(err*z>0,np.maximum(lift,0.)-used,used-np.minimum(lift,0.))
        free = np.clip(room/.12,0.,1.)
        grad = unit-(1.-free)*z*up
        slide = constrain(slide+grad*err/(1.04-(1.-free)*z*z))

    # Minimize correction jitter across adjacent samples.
    # Do not let filtering introduce stretch or a new bend error.
    if len(slide) > 2:
        avg = slide.copy()
        avg[1:-1] = .25*(slide[:-2]+2.*slide[1:-1]+slide[2:])
        smooth = constrain(avg)
        diff = abs(length(hand-shoulder-smooth)-preferred)
        margin = np.minimum(a+b-preferred,preferred-abs(a-b))
        slide += (smooth-slide)*np.clip(1.-diff/.14,0.,1.)*np.clip(margin/.6,0.,1.)
    # At full extension a small span error produces a large bend error.
    # Refine only along the chest plane with the wrist and height locked.
    reach = hand-shoulder-slide
    axial = np.sum(reach*up,axis=1,keepdims=True)
    horizontal = reach-axial*up
    radius = length(horizontal)
    goal = np.sqrt(np.maximum(0.,preferred**2-axial**2))
    direction = horizontal/np.maximum(radius,1.e-8)
    along = np.sum(slide*direction,axis=1,keepdims=True)
    room = np.sqrt(np.maximum(0.,1.92**2-length(slide)**2+along**2))
    step = np.clip(radius-goal, -room-along, room-along)
    # Fade near a vertical pole. Keep the extra motion within 0.55 units.
    slide += direction*np.clip(step,-.55,.55)*np.clip(radius/2.,0.,1.)
    # The unadjusted triangle is feasible. A step back to it is always
    # available if an outstretched pose reaches a singularity.
    span = length(hand-shoulder-slide)
    bad = (span > a+b) | (span < abs(a-b))
    if bad.any():
        lo = np.zeros_like(span)
        hi = np.ones_like(span)
        for _ in range(14):
            mid = (lo+hi)*.5
            size = length(hand-shoulder-mid*slide)
            valid = (size <= a+b) & (size >= abs(a-b))
            lo,hi = np.where(valid,mid,lo),np.where(valid,hi,mid)
        slide = np.where(bad,lo*slide,slide)
    start = shoulder+slide
    # For equal weights, maximize agreement with both source directions
    # around the remaining circle of possible elbow positions.
    upper = safe_unit(elbow-shoulder)
    lower = safe_unit(wrist-elbow)
    hint = start + upper/a - lower/b
    return start, elbow_at(start, hand, hint, a, b)


def fit(mover, moves, weapons, out, joint):
    rest, number = mover.rest, mover.humanoid.number
    primary, spacing = mover.grip_fit
    lifts = {}
    arms, grip, source, hilt, goals = {}, {}, {}, {}, {}

    def sample(bone):
        return point(moves[:,rest.source[bone]], rest.carry[bone].point)

    # Keep the JA neck length and native gaze. Absorb a small part of the
    # torso mismatch across the entire neck and face, never the head alone.
    fold(mover, moves, out, joint)
    offset = sample("cranium") - point(out[:,number["cranium"]],joint("cranium"))
    shift = limit(offset*.65, .52)
    for name in ("cervical", "cranium", *HEAD_BONES):
        out[:,number[name],:,3] += shift

    for side in "rl":
        neck,upper,lower,hand = [side+s for s in ("clavical","humerus","radius","hand")]
        base = point(out[:,number["thoracic"]],joint(neck))
        target, middle, end = [sample(bone) for bone in (upper,lower,hand)]
        old = mover._turn(moves,neck)
        initial = old @ (joint(upper)-joint(neck))
        # Reconstruct the animated shoulder girdle on JA. Preserve native
        # forward reach and width where possible, adapting narrow rigs.
        chest = out[:,number["thoracic"],:,:3]
        collar = point(out[:,number["cervical"]], joint("cervical"))
        neutral = joint(upper)-joint("cervical")
        relative = np.einsum("tij,ti->tj", chest, target-collar)
        change = neutral + mover.source_fit[side] - relative
        # Small differences keep the original silhouette. For large ones
        # limit the residual so the arm cannot sink into the torso.
        retain = np.array([1., 1., .68])
        correction = change-retain*np.tanh(change/retain)
        # When the neutral target already fits the native height, avoid
        # introducing a larger deviation through lateral adjustments.
        if mover.source_fit.get("large", False):
            correction[:,2] = change[:,2] - .15*np.tanh(change[:,2]/.15)
        anchor = target + np.einsum("tij,tj->ti", chest, correction)
        # Allow protraction along the reach direction for long extensions.
        span = sum(np.linalg.norm(joint(x)-joint(y)) for x,y in ((upper,lower),(lower,hand)))
        ray = end-anchor
        stretch = np.maximum(0., length(ray)-span+.12)
        slide = safe_unit(ray) * (.78*np.tanh(stretch/.95))
        vertical = chest[:,:,2]
        slide -= vertical*np.sum(slide*vertical,axis=1,keepdims=True)
        anchor += slide
        aim = anchor-base
        ideal = shortest_turn(initial,aim) @ old
        arm = ideal @ (joint(upper)-joint(neck))
        pivot = base + limit(aim-arm, 2.4)
        shoulder = pivot+arm
        out[:,number[neck]] = moved(ideal,joint(neck),pivot)
        lifts[side] = np.sum((collar + np.einsum("tij,tj->ti",chest,neutral+mover.source_fit[side])
                              - shoulder)*vertical,axis=1,keepdims=True)
        a = np.linalg.norm(joint(lower)-joint(upper))
        b = np.linalg.norm(joint(hand)-joint(lower))
        elbow = shoulder+safe_unit(middle-target)*a
        wrist = elbow+safe_unit(end-middle)*b
        arms[side]=(shoulder,elbow,wrist,a,b)
        palm = mover.hilts[side][:,3]-joint(hand)
        grip[side] = mover._turn(moves,hand) @ palm
        src = moves[:,rest.source[hand]]
        source[side] = end + grip[side]
        hilt[side] = (weapons[side].copy() if side in weapons else ghoul2.multiply(src,mover.grips[side][None]))
        # Keep the source elbow plane, especially near extension.
        # Let bent arms absorb some collar movement without forcing a
        # straight arm to lock at the end of its reach.
        # Limit the adjustment on collapsed poses, where the source
        # torso can fold further than the rigid JA spine permits.
        direction = safe_unit(wrist-shoulder)
        delta = limit((end-wrist)*.84, 1.65)
        along = np.sum(delta*direction, axis=1, keepdims=True)
        spare = np.maximum(0., a+b-length(wrist-shoulder))
        delta -= direction*(along-np.clip(along, -.2*spare, .48*spare))
        goals[side] = project(arms[side], wrist+delta)
    axis = hilt["r"][...,2]
    weight = np.zeros((len(moves),1))
    if "l" not in weapons and "r" in weapons:
        radius = np.linalg.norm(mover.hilts["l"][:,3]-joint("lhand"))
        weight = support_weight(source["l"],source["r"],axis,spacing,radius)
        if weight.any():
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
        old_start = shoulder
        shoulder,hinge = align_elbow(arms[side], constrained, chest[:,:,2], lifts[side],
                                      mover.source_fit.get("settle", 0.))
        collar_index = number[side+"clavical"]
        out[:,collar_index,:,3] += shoulder-old_start
        anchors[side]=(shoulder,hinge,constrained)
        mover.given[side]=0.0
        attached = constrained + grip[side] + primary*hilt[side][...,2]
        # Grapples, throws and dropped weapons can separate from the palm.
        # Ease out of the grip solve instead of teleporting the tag back.
        if side in weapons:
            offset = weapons[side][...,3] - sample(side+"hand")
            t = np.clip((length(offset)-7.)/4., 0., 1.)
            attached += t*t*(3.-2.*t)*(weapons[side][...,3]-attached)
        hilt[side][...,3] = attached
    # A JA tunic has a high inner collar relative to the outside of the
    # shoulder. Settle the neckline on relaxed guards without moving the
    # grip, changing arm lengths or changing the direction of the face.
    drop = mover.source_fit.get("collar_drop", 0.)
    if drop:
        down = -drop*chest[:,:,2]
        for name in ("cervical", "cranium", *HEAD_BONES):
            out[:,number[name],:,3] += down
        out[:,number["thoracic"],:,3] += .72*down
        out[:,number["upper_lumbar"],:,3] += .32*down
        for side in "rl":
            name = side+"clavical"
            shoulder = anchors[side][0]
            current = out[:,number[name]]
            pivot = point(current, joint(name))
            turn = shortest_turn(shoulder-pivot,shoulder-pivot-.72*down) @ current[:,:,:3]
            base = shoulder-turn@(joint(side+"humerus")-joint(name))
            out[:,number[name]] = moved(turn,joint(name),base)
    return anchors,hilt

def reach_scale(leg, spine):
    if abs(leg-1.) < .05 and spine > leg+.05:
        return (leg+spine)*.5
    return spine


def reference(fighter, names, bind, matrices, blades, clip=""):
    """Fit the displayed source binding, in place, to a canonical human T-pose.

    Rotations in the library are bind-relative. The same clip can have several
    bindings. Transfer its actual joint paths rather than decoding the name on
    another fighter's skeleton. Normalize leg and torso scales independently.
    """
    mover,rest=fighter.mover,fighter.rest
    lookup={name:i for i,name in enumerate(names)}
    def at(bone):
        i=lookup[bone]
        return point(matrices[:,i],bind[i])
    hips=["hip_"+s+"_g" for s in "RL"]
    base=np.mean([bind[lookup[n]] for n in hips],axis=0)
    center=np.mean([at(n) for n in hips],axis=0)
    leg=rest.carry["pelvis"].point[2]/base[2]
    neck=bind[lookup["head_g"]][2]-base[2]
    spine=(rest.carry["cranium"].point[2]-rest.carry["pelvis"].point[2])/neck
    # Shorter torsos on full-height rigs still have near-human arm spans.
    # Split the difference with the measured leg scale for reach targets.
    reach = reach_scale(leg, spine)
    origin=center.copy()
    # Scale the stance, never multiply the height of a jump by the leg ratio.
    origin[:,2]+=(leg-1)*np.minimum(center[:,2],base[2])
    hips_ja = np.mean([rest.joints[mover.humanoid.number[s+"femurYZ"]]
                       for s in "rl"],axis=0)
    if leg > 1.5:
        # On an inverted short rig the head, not the feet, determines the
        # clearance. Blend the two height offsets through the somersault.
        rise = (at("head_g")-center)[:,2]
        inverted = np.clip(-rise/neck, 0., 1.)
        inverted *= inverted*(3.-2.*inverted)
        head_lift = -(spine-1.)*rise
        origin[:,2] += inverted*(center[:,2]+head_lift-origin[:,2])
    count=len(matrices)
    moves=np.broadcast_to(np.eye(3,4),(count,len(rest.bind),3,4)).copy()
    for i,name in enumerate(fighter.skeleton.names):
        key=name
        if key not in lookup:
            if key.startswith("toe_"):
                key=key.replace("toe_","toe_01_")
            elif "_L_" in key or "_R_" in key:
                side="L" if "_L_" in key else "R"
                key=("elbow_" if key.startswith("forearmTwist") else "wrist_")+side+"_g"
            elif key=="spine1_g":
                key="spine2_g"
            else:
                continue
        if key not in lookup:
            continue
        rot=matrices[:,lookup[key],:,:3]
        scale=leg if key.startswith(("ankle","hip","knee","toe")) else reach
        place=origin+(at(key)-center)*scale
        if leg > 1.5 and key.startswith(("ankle","hip","knee","toe")):
            # The hip spacing follows the JA pelvis, not the leg scale.
            side = "R" if "_R_" in key else "L"
            hip = at("hip_"+side+"_g")
            offset = rest.joints[mover.humanoid.number[side.lower()+"femurYZ"]]-hips_ja
            place = origin + matrices[:,lookup["root_pelvis_g"],:,:3] @ offset + (at(key)-hip)*leg
        pivot=rest.bind[i]
        if name=="root_pelvis_g":
            pivot=rest.carry["pelvis"].point
            # Pin the midpoint between the JA hips, not the pelvis bone origin.
            place=origin - rot @ rest.carry["pelvis"].turn.T @ (
                hips_ja-rest.joints[mover.humanoid.number["pelvis"]])
        moves[:,i]=moved(rot,pivot,place)
    # Store each shoulder's animated displacement relative to its own
    # neutral collar in the source chest frame. In particular a bent-over
    # character's shrug is not along world Z.
    # Some effects animate the spine translations beyond zero length.
    # Measure axial shortening in the source joint's own frame.
    axis = matrices[:,lookup["spine2_g"],:,2]
    segment = at("spine3_g")-at("spine2_g")
    height = bind[lookup["spine3_g"]][2]-bind[lookup["spine2_g"]][2]
    if height <= 1e-5:
        raise ValueError("Invalid spine bind height")
    collapse = np.clip((.7-np.sum(segment*axis,axis=1)/height)/1.45,0.,1.)
    shrug = {"fold":collapse*collapse*(3.-2.*collapse),"large":leg<.9}
    # Take the slack out of the collar on relaxed guards only. The hand
    # goals are already locked when the arm fit applies this preference.
    if clip == "mace_nav_altidle":
        shrug["collar_drop"] = .73
        shrug["settle"] = .30
    elif clip in ("vader_nav_idle", "vader_nav_idlealt", "vader_nav_stalk_idle",
                  "vader_nav_stalk_idlealt"):
        shrug["collar_drop"] = .55
    chest = matrices[:,lookup["spine3_g"],:,:3]
    for side in "rl":
        bone = "shoulder_"+side.upper()+"_g"
        offset = at(bone)-at("neck_g")
        neutral = bind[lookup[bone]]-bind[lookup["neck_g"]]
        shrug[side] = np.einsum("tij,ti->tj", chest, offset)-neutral
    weapons={}
    for side,slot in (("r","blade1"),("l","blade2")):
        if slot not in blades:
            continue
        mat=blades[slot].astype(float)
        mat[...,3]=origin+(mat[...,3]-center)*reach
        weapons[side]=mat
    previous = getattr(mover, "source_fit", False)
    mover.source_fit = shrug
    try:
        final = mover.final(moves,weapons)
    finally:
        mover.source_fit = previous
    if not np.isfinite(final).all():
        raise ValueError("Invalid source retarget")
    return fighter.unpacked(ghoul2.pack_frames(fighter.humanoid.parents,final)),weapons

def cloak_only(row, names, bind, matrices):
    """Distinguish a cloak layer in a displaced T-pose from a playable take."""
    name = row["clip"].lower()
    if row["folder"] != "cloak" or not ("anakin" in name or "vader" in name):
        return False
    indices = [names.index(k+"_"+s+"_g") for s in "RL"
               for k in ("shoulder","elbow","wrist","hip","knee","ankle")]
    indices.extend(names.index(k) for k in ("neck_g","head_g","spine3_g"))
    tracks = matrices[:,indices]
    # The layer can have a constant root translation. All body axes must
    # remain in bind orientation and all joints share the same offset.
    rotation = tracks[...,:3]
    if not np.allclose(rotation, np.eye(3), atol=1e-4):
        return False
    delta = (rotation @ bind[indices,:,None])[...,0]+tracks[...,3]-bind[indices]
    return np.allclose(delta, delta[0,0], atol=1e-3)


def rebuild(game, base, out):
    """Write sidecar takes. Leave the source catalogue and saved pick IDs intact."""
    import base64
    import functools
    import json
    import re
    import zlib
    from . import ja, ja_emitter, ja_review
    from .animforge import resource, as_json

    data = out / "ForgeData"
    fighter = ja.Fighter(game, base, "anakin", fit_arms=True)
    saber = ja_emitter.Single(base, fighter.humanoid)

    def read(key):
        if not re.fullmatch(r"[a-zA-Z0-9_-]+", key):
            raise ValueError(key)
        script = (data / (key+".js")).read_bytes().strip()
        ident, blob = json.loads(script[len("forgeLoad(..."):-2])
        if ident != key:
            raise ValueError(key)
        body = blob if isinstance(blob, str) else blob["body"]
        buf = zlib.decompress(base64.b64decode(body))
        end = 4 + int.from_bytes(buf[:4], "little")
        header = json.loads(buf[4:end])
        arrays = {}
        for name, spec in header["arrays"].items():
            if name in ("matrices", "joints", "blade1", "blade2"):
                arrays[name] = np.frombuffer(buf, dtype=spec["type"], count=np.prod(spec["shape"]),
                                             offset=end+spec["at"]).reshape(spec["shape"])
        return header, arrays

    @functools.lru_cache(None)
    def rig(key):
        header, arrays = read(key)
        return header["bones"], arrays["joints"].astype(float)

    def records(name):
        return json.loads((out / (name+".json")).read_text(encoding="utf-8"))

    rows = {r["path"]:r for r in records("originals")}
    mapped = records("mapped")
    results = {}

    def convert(model, key, row):
        if key in results:
            if results[key]["model"] != model:
                raise ValueError("Ambiguous native binding "+key)
            return
        names, bind = rig(model)
        header, a = read(key)
        if header["frames"] != row["frames"] or abs(header["seconds"]-row["seconds"]) > 1e-6:
            raise ValueError("Timing mismatch "+key)
        final, weapons = reference(fighter, names, bind, a["matrices"].astype(float), a, row["clip"])
        take = ja_review.motion(row["clip"], fighter.humanoid, fighter.hilts, final,
                                header["seconds"]*1000, left="l" in weapons, saber=saber)
        output = "pose46_"+key
        resource(data, output, take)
        results[key] = dict(key=output, model=model, hands="".join(sorted(weapons)),
                            cloakOnly=bool(cloak_only(row, names, bind, a["matrices"])),
                            sha256=row["sha256"])

    for path, ref in mapped.items():
        row = rows[path]
        if ref["sha256"] != row["sha256"]:
            raise ValueError(path)
        convert(row["model"], row["key"], row)
        if len(results) % 200 == 0:
            print("Fitted",len(results),flush=True)
    if (out/"combos.json").exists():
        for combo in records("combos"):
            if all(p["path"] in mapped for p in combo["parts"]):
                for part in combo["parts"]:
                    convert(combo["model"], part["native"], rows[part["path"]])
    (out/"fidelity.json").write_text(as_json(results), encoding="utf-8")
    print("Source bindings", len(results))
