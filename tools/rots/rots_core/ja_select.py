"""Assemble an isolated JA stroke with vanilla timing, lower body and seams."""
from pathlib import Path
import math
import numpy as np
from . import ghoul2, ja, ja_arms, ja_blend, ja_match, ja_rank
from .audit_md import frames
from .inventory import digest
from .ja_rest import moved, shortest_turn

VERSION="ja-select-1.6"
point=ja_arms.point
norm=ja_rank.norm


def soft_switch(t):
    x=np.clip(t,0,1)
    return x*x*(3-2*x)


def mix_turns(a,b,share):
    """Short way around each joint. Work in a continuous hemisphere at the seams."""
    diff=b @ a.swapaxes(-1,-2)
    turn=ja_blend.followed(diff, len(a)//2)
    return ja_blend.turns_of(turn*share[:,None,None]) @ a


def timeline(source, target):
    # Limit how much phase matching can move the fastest samples relative
    # to a linear trim, rather than stretching one frame into a hold.
    mapped=ja_rank.sample_times(source,target,len(target))
    line=np.linspace(0,len(source)-1,len(target))
    warp=np.diff(mapped)/np.diff(line)
    biggest=max(0,float(np.max(np.abs(warp-1))))
    return line+(mapped-line)*min(1,.4/max(biggest,1e-8))


def moving_turns(first, last, weight):
    # Both poses vary with time. Follow the same quaternion hemisphere
    # through the cut so a near-180 degree swing cannot reverse a wrist.
    turn = ja_blend.followed(last @ first.swapaxes(-1, -2), len(first) // 2)
    return ja_blend.turns_of(weight[:, None] * turn) @ first


def supported_spine(rotations, source, base, n, share, support):
    """Place the spine above the pelvis that actually drives these feet."""
    back = [n[a] for a in ("lower_lumbar", "upper_lumbar", "thoracic", "cervical", "cranium")]
    hip, ribs = n["pelvis"], n["thoracic"]
    if support in ("pelvis", "gesture"):
        # The donor can turn its hips by more than 100 degrees in a cut.
        # Apply its relative back movement to the existing JA pelvis.
        relative = base[:, hip] @ source[:, hip].swapaxes(-1, -2)
        rotations[:, back] = mix_turns(base[:, back], relative[:, None] @ source[:, back], share)
        if support == "gesture":
            # A grounded excerpt can still have a head pitched for a jump.
            # Keep its local gesture relative to the interpolation between
            # the two boundary orientations, applied to JA's existing gaze.
            ids = back[-2:]
            section = source[:, ids]
            time = np.linspace(0., 1., len(share))
            straight = ja_blend.straight(section[0], section[-1], time)
            change = ja_blend.limited(section @ straight.swapaxes(-1, -2), ja_blend.SWUNG)
            rotations[:, ids] = mix_turns(base[:, ids], change @ base[:, ids], share)
    elif support == "stance":
        # For a large body turn keep the JA weight shift. Spread the
        # remaining difference over the spine within the JA joining budget.
        change = rotations[:, ribs] @ base[:, ribs].swapaxes(-1, -2)
        travel = ja_blend.followed(change, len(share) // 2)
        travel *= np.minimum(1., ja_blend.SWUNG / np.maximum(norm(travel)[:, None], 1e-8))
        new = ja_blend.turns_of(travel) @ base[:, ribs]
        head = new @ rotations[:, ribs].swapaxes(-1, -2)
        rotations[:, back[3:]] = head[:, None] @ rotations[:, back[3:]]
        for k, r in enumerate(back[:3]):
            rotations[:, r] = ja_blend.turns_of(travel * ((k + 1) / 3)) @ base[:, r]
    else:
        raise ValueError("Unknown spine fit")
    for side in "rl":
        bone = n[side + "clavical"]
        rotations[:, bone] = rotations[:, ribs] @ base[:, ribs].swapaxes(-1, -2) @ base[:, bone]


def grasp(fighter, rotations, standard, share, support, stock_grip=False):
    """Use the blade direction, never the prop's axial roll, to guide the palm."""
    n = fighter.humanoid.number
    tag = n["rhang_tag_bone"]
    ja_axis = standard[:, tag, :, :3] @ fighter.hilts["r"][:, 2]
    new_axis = rotations[:, tag] @ fighter.hilts["r"][:, 2]
    grip_aim = shortest_turn(ja_axis, new_axis)
    for side in "rl":
        w = n[side + "hand"]
        adj = grip_aim @ standard[:, w, :, :3]
        if side == "l":
            target = n["lradius"]
            free = rotations[:, target] @ standard[:, target, :, :3].swapaxes(-1, -2) @ standard[:, w, :, :3]
            adj = moving_turns(free, adj, support)
        # A released or rolled source hilt can point through the side of
        # the JA hand. At those measured cuts, recover the stock grip on
        # the new axis, keeping the stock finger curl. No turn of the prop.
        weight = 1. - (1. - share) ** 2 if stock_grip and side == "r" else .5 * share
        rotations[:, w] = moving_turns(rotations[:, w], adj, weight)
        for finger in ("_d1", "_d2", "_d4"):
            for k in ("_j1", "_j2"):
                j = n[side + finger + k]
                rotations[:, j] = rotations[:, w] @ standard[:, w, :, :3].swapaxes(-1, -2) @ standard[:, j, :, :3]


def unwind(fighter, pose, standard, side, share):
    """Carry forearm roll through the forearm instead of shearing the wrist.

    All wrist, elbow, finger, shoulder and weapon endpoints stay put. Match
    pronation to the stock hand's local orientation at this point of the cut.
    """
    n = fighter.humanoid.number
    ref = fighter.rest.joints
    radius, twist, palm = (n[side + part] for part in ("radius", "radiusX", "hand"))
    elbow = point(pose[:, radius], ref[radius])
    wrist = point(pose[:, palm], ref[palm])
    # Among all forearm rotations that place the wrist at its solved point,
    # use the closest to the stock palm-relative turn. Keep a continuous
    # roll as the palm swings through the cut.
    current = pose[:, radius, :, :3]
    goal = pose[:, palm, :, :3] @ standard[:,palm,:,:3].swapaxes(-1,-2) @ standard[:,radius,:,:3]
    bone = ref[palm] - ref[radius]
    closest = shortest_turn(goal @ bone, wrist - elbow) @ goal
    delta = closest @ current.swapaxes(-1,-2)
    roll = ja_blend.followed(delta,len(delta)//2)
    # Rotate both forearm bones about the solved axis.
    axis = (wrist - elbow) / np.maximum(norm(wrist - elbow)[:,None],1e-8)
    amount = np.sum(roll*axis, axis=-1)
    amount = np.unwrap(amount)
    amount -= 2 * np.pi * round(np.median(amount) / (2 * np.pi))
    fix = ja_blend.turns_of(axis * (amount * share)[:,None])
    for part in (radius,twist):
        pivot = point(pose[:,part],ref[part])
        new = elbow + np.einsum("fij,fj->fi",fix,pivot-elbow)
        pose[:,part] = moved(fix @ pose[:,part,:,:3],ref[part],new)


def guide_weapon(fighter, rotations, standard, support, head):
    """Correct a measured reach loss without borrowing JA's axial roll."""
    if not head:
        return
    n = fighter.humanoid.number
    tag = n["rhang_tag_bone"]
    axis = fighter.hilts["r"][:, 2]
    turn = shortest_turn(rotations[:, tag] @ axis, standard[:, tag, :, :3] @ axis)
    adjust = ja_blend.followed(turn, len(turn) // 2)
    change = ja_blend.turns_of(adjust * head)
    rotations[:, tag] = change @ rotations[:, tag]
    rotations[:, n["rhand"]] = change @ rotations[:, n["rhand"]]
    rotations[:, n["lhand"]] = (ja_blend.turns_of(adjust * (head * support)[:, None]) @
                                rotations[:, n["lhand"]])


def extension_limits(fighter, standard, clip):
    """Stop the fit straightening a bent arm to solve a blade mismatch.

    Both sources already have JA proportions. Use the longer reach at
    each paired sample, so an extension in either reference is possible.
    """
    def reach(data, side):
        def joint(name):
            bone = fighter.humanoid.number[side + name]
            return point(data[:, bone], fighter.rest.joints[bone])
        return ja_arms.length(joint("hand") - joint("humerus"))

    return {s: np.maximum(reach(standard, s), reach(clip, s)) for s in "rl"}


def tip_target(original, rw, local, offset, forward):
    """Derive a wrist target from the actual emitter when the saber is in front.

    The new blade retains its orientation and the grip remains attached.
    Only the requested fraction of the tip residual steers the hand.
    """
    if not 0 <= forward <= 1 or local is None or np.shape(local) != (3,) or not np.isfinite(local).all():
        raise ValueError("Invalid reach fit")
    tip = original[..., 3] + original[..., :3] @ local
    target = tip - rw @ local - offset
    lead = np.maximum(0., -tip[:, 1])
    weight = forward * soft_switch(lead / max(1e-8, float(lead.max())))
    return target, weight[:, None]


def edge_influence(count, anchored):
    """Use a second exact key at each end only where there is room."""
    if count < 2 or (anchored and count < 10):
        raise ValueError("Too few keys for the requested entry and return")
    t = np.linspace(0., 1., count)
    step = 1. / (count - 1)
    margin = max(.29, (2 if anchored else 3) * step)
    return soft_switch((np.minimum(t, 1. - t) - (step if anchored else 0.)) / margin)


def constrain(fighter, standard, clip, share, support, spine, head=0.0, depth=0.0, *,
              forward=0., local_tip=None, limit_bend=False, stock_grip=False):
    """Preserve stock footwork and engine movement. Only the upper body changes.

    Orientations come from the fitted motion in character space. Attach each
    child at its JA joint. A common hand target is constrained only when the
    source palm actually supports the saber, allowing one-handed releases.
    """
    n=fighter.humanoid.number
    joint=lambda name: fighter.rest.joints[n[name]]
    pose=standard.copy()
    rotations=mix_turns(standard[...,:3],clip[...,:3],share)
    supported_spine(rotations, clip[..., :3], standard[..., :3], n, share, spine)
    if not 0 <= head <= .5 or not 0 <= depth <= .5:
        raise ValueError("Invalid JA orientation or wrist contribution")
    guide_weapon(fighter, rotations, standard, support, head)
    grasp(fighter, rotations, standard, share, support, stock_grip)
    arms={}
    offsets={}
    def follow(child,parent):
        pose[:,n[child]]=moved(rotations[:,n[child]],joint(child),point(pose[:,n[parent]],joint(child)))
    for child,parent in (("lower_lumbar","pelvis"),("upper_lumbar","lower_lumbar"),("thoracic","upper_lumbar"),
                         ("cervical","thoracic"),("cranium","cervical")):
        follow(child,parent)
    for bone in ja.ja_rest.HEAD_BONES:
        pose[:,n[bone]]=pose[:,n["cranium"]]
    for side in "rl":
        prev="thoracic"
        for part in ("clavical","humerus","radius","hand"):
            follow(side+part,prev)
            prev=side+part
        upper,lower,hand=[side+b for b in ("humerus","radius","hand")]
        shoulder,elbow,wrist=[point(pose[:,n[b]],joint(b)) for b in (upper,lower,hand)]
        arms[side]=(shoulder,elbow,wrist,np.linalg.norm(joint(upper)-joint(lower)),np.linalg.norm(joint(lower)-joint(hand)))
        offsets[side]=rotations[:,n[hand]]@(fighter.hilts[side][:,3]-joint(hand))

    def blade(data):
        return ghoul2.multiply(data[:,n["rhang_tag_bone"]],fighter.hilts["r"][None])
    original=blade(standard)
    rw=rotations[:,n["rhang_tag_bone"]]@fighter.hilts["r"][:,:3]
    axis=rw[...,2]
    primary,spacing=fighter.mover.grip_fit
    palms={s:point(standard[:,n[s+"hand"]],fighter.hilts[s][:,3]) for s in "rl"}
    support_ja=ja_arms.support_weight(palms["l"],palms["r"],original[...,2],spacing,
                                      np.linalg.norm(fighter.hilts["l"][:,3]-joint("lhand")))[:,0]
    weight=(1-share)*support_ja+share*support
    # Preserve the JA hand spacing approaching the seams.
    rest_gap=palms["l"]-palms["r"]
    rest_offset=original[...,3]-palms["r"]
    gap=offsets["r"]-offsets["l"]+rest_gap*(1-share[:,None])-axis*(spacing*share[:,None])
    limits = extension_limits(fighter, standard, clip) if limit_bend else {"l": None, "r": None}

    def project(side, where):
        return ja_arms.project(arms[side], where, limits[side])

    wrists={s:arms[s][2] for s in "rl"}
    if depth:
        # Derive a wrist target before the two-hand intersection. Reapply
        # the two-link bounds and leave a released support arm free.
        for side in "rl":
            w = wrists[side]
            target = point(standard[:, n[side+"hand"]], joint(side+"hand"))
            amount = depth if side == "r" else depth * support[:, None]
            wrists[side] = project(side, w + (target - w) * amount)
    if forward:
        offset = offsets["r"] + rest_offset * (1-share[:, None]) + axis * (primary*share[:, None])
        target, amount = tip_target(original, rw, local_tip, offset, forward)
        for side in "rl":
            w = wrists[side]
            goal = target if side == "r" else target + gap
            portion = amount if side == "r" else amount * support[:, None]
            wrists[side] = project(side, w + (goal-w) * portion)
    left_at_right=wrists["l"]-gap
    right=.5*(wrists["r"]+left_at_right)
    for _ in range(12):
        right=project("r",project("l",right+gap)-gap)
        if np.max(norm(right+gap-project("l",right+gap)))<1e-5:
            break
    for side,goal in (("r",right),("l",right+gap)):
        shoulder,hint,wrist,a,b=arms[side]
        target=project(side,wrists[side]+weight[:,None]*(goal-wrists[side]))
        # Reconcile the original elbow plane and the one suggested by
        # the stock wrist. Project this hint onto the two-link solution.
        w, rad = n[side+"hand"], n[side+"radius"]
        ideal = rotations[:, w] @ standard[:, w, :, :3].swapaxes(-1, -2) @ standard[:, rad, :, :3]
        preferred = target - ideal @ (joint(side + "hand") - joint(side + "radius"))
        # A stronger palm correction also needs its forearm plane. Solve
        # the elbow on the same pair of segment lengths in both cases.
        follow_grip = 1. if stock_grip and side == "r" else .5
        pole = hint + (preferred - hint) * (follow_grip * share[:, None])
        elbow=ja_arms.elbow_at(shoulder,target,pole,a,b)
        for part,old,new,start in (("humerus",hint-shoulder,elbow-shoulder,shoulder),("radius",wrist-hint,target-elbow,elbow)):
            lean=shortest_turn(old,new)
            parent=side+part
            for name in (parent,parent+"X"):
                place=start if name==parent else point(pose[:,n[parent]],joint(name))
                pose[:,n[name]]=moved(lean@rotations[:,n[name]],joint(name),place)
        hand=side+"hand"
        pose[:,n[hand]]=moved(rotations[:,n[hand]],joint(hand),target)
        for finger in ("_d1","_d2","_d4"):
            key=side+finger
            follow(key+"_j1",hand)
            follow(key+"_j2",key+"_j1")
        if side=="r":
            place=target+offsets["r"]+rest_offset*(1-share[:,None])+axis*(primary*share[:,None])
            world=np.concatenate([rw,place[...,None]],axis=-1)
            pose[:,n["rhang_tag_bone"]]=ghoul2.multiply(world,ghoul2.invert(fighter.hilts["r"])[None])
        else:
            follow("lhang_tag_bone",hand)
    for side in "rl":
        unwind(fighter, pose, standard, side, share)
    pose[0]=standard[0]
    pose[-1]=standard[-1]
    return pose,weight


def centre_arc(fighter, standard, pose, share):
    """Aim the whole arc with a smooth rib cage turn, never bend a wrist to fit.

    At the entry and exit there is no adjustment. A rigid correction shared
    by both arms and both tags preserves grip, head clearance and blade shape.
    The original pipeline's angular budget bounds this alignment.
    """
    n = fighter.humanoid.number
    pivot = n["thoracic"]
    origin = point(pose[:, pivot], fighter.rest.joints[pivot])
    def shaft(data):
        tag = ghoul2.multiply(data[:, n["rhang_tag_bone"]], fighter.hilts["r"][None])
        return tag[..., 3] + tag[..., 2] * ja_match.BLADE - origin
    turns = shortest_turn(shaft(pose), shaft(standard))
    # A single median correction leaves the tip short in the front
    # half of several yellow cuts. Fit a smooth path through the
    # same angular budget with both hands attached.
    wanted = ja_blend.logs(turns)
    count = len(share)
    # Regularize the change of angular velocity at an eighth of the
    # cut. This is measured in stroke phase, independent of the fps.
    second = np.diff(np.eye(count), n=2, axis=0) * ((count - 1) / 8) ** 2
    limit = ja_blend.SWUNG
    arc = np.linalg.solve(np.eye(count) + second.T @ second, wanted)
    arc *= np.minimum(1., limit / np.maximum(norm(arc), 1e-8))[:, None]
    correction = ja_blend.turns_of(share[:, None] * arc)
    chosen = {pivot}
    for group in ghoul2.steps(fighter.humanoid.file.parents)[1:]:
        chosen.update(i for i in group if fighter.humanoid.file.parents[i] in chosen)
    chosen = sorted(chosen)
    out = pose.copy()
    upper = pose[:, chosen].copy()
    upper[..., :3] = correction[:, None] @ upper[..., :3]
    relative = upper[..., 3] - origin[:, None]
    upper[..., 3] = origin[:, None] + np.einsum("fij,fkj->fki", correction, relative)
    out[:, chosen] = upper
    out[[0, -1]] = standard[[0, -1]]
    return out, float(np.degrees(norm(arc).max()))


def donor_amount(record):
    amount = record.get("donor", 1.)
    if type(amount) not in (int, float) or not 0 < amount <= 1:
        raise ValueError("Invalid donor contribution")
    return float(amount)


def compose(fighter,record,spec,*,align=False,local_tip=None):
    name=record["source"]
    first,last=int(record["first"]),int(record["last"])
    path=fighter.paths[name]
    if path.lower()!=record["path"].lower() or digest(fighter.game.read(path))!=record["sha256"]:
        raise ValueError("Source path or digest mismatch")
    if float(record["air"])>2.5:
        raise ValueError("An aerial passage cannot be used for a grounded slash")
    file=fighter.humanoid.file
    idx=frames(spec)
    standard=file.final(idx)
    # Reuse the same 60 Hz decoder and arm solver as the audit, with no
    # locomotion sidecar or lift. first and last are inclusive source ticks.
    stop=ja.bnm.Animation(fighter.game.read(path),path).ticks
    if first<0 or last>=stop or last<=first:
        raise ValueError("Invalid source range")
    full=fighter._converted(name,False,np.arange(stop))
    if full.hands!="r":
        raise ValueError("Single-saber mapping requires an attached right-hand blade")
    src=full.final[first:last+1]
    if float(full.air[first:last+1].max())>2.5:
        raise ValueError("Source leaves the floor")
    source_tip=ja_match.tip(ja_match.path(fighter,src))
    stock_tip=ja_match.tip(ja_match.path(fighter,standard))
    at=timeline(source_tip,stock_tip)
    joiner=ja_blend.joiner(fighter)
    aligned=joiner.at_times(src,at)
    support=ja_rank.lerp(fighter.mover.support[first:last+1],at)
    anchor = record.get("anchor", False)
    limit = record.get("limit_bend", False)
    grip = record.get("stock_grip", False)
    if not all(isinstance(s, bool) for s in (anchor, limit, grip)):
        raise ValueError("Invalid grip or edge setting")
    share = edge_influence(len(standard), anchor)
    # Retain more of this slot's native JA pose where a donor changes
    # contact. The timing grid and arc alignment retain their full weight.
    amount = donor_amount(record)
    aligned, contact = constrain(fighter, standard, aligned, share * amount, support, record["spine"],
                                 *record.get("guide", (0., 0.)), forward=record.get("forward", 0.),
                                 local_tip=local_tip, limit_bend=limit, stock_grip=grip)
    if align:
        aligned,_ = centre_arc(fighter,standard,aligned,share)
    if anchor:
        aligned[[1, -2]] = standard[[1, -2]]
    if not np.isfinite(aligned).all():
        raise ValueError("Nonfinite pose")
    packed=ghoul2.pack_frames(file.parents,aligned)
    # Retain exact packed bytes in all unrelated tracks, not a second quantization.
    same=np.all(standard==aligned,axis=(0,2,3))
    # A track is only independent if its parent is unchanged too.
    for group in ghoul2.steps(file.parents)[1:]:
        for child in group:
            same[child]=same[child] and same[file.parents[child]]
    packed[:,same]=file.packed[idx][:,same]
    keep = [0, 1, -2, -1] if anchor else [0, -1]
    packed[keep] = file.packed[idx[keep]]
    final=fighter.unpacked(packed)
    return packed,final,at+first,contact


def compare(fighter, standard, result, contact):
    """Report the actual delivered pose after GLA quantization, not its pre-blend target."""
    from .ja_audit import inspect_pose
    n=fighter.humanoid.number
    t0,t1=[ja_match.tip(ja_match.path(fighter,f)) for f in (standard,result)]
    limits,values=ja_match.direction(t0[None]),ja_match.direction(t1[None])
    heading=ja_rank.angle(limits[0][0],values[0][0])
    q=inspect_pose(fighter,result,contact)
    def series(tip):
        length=norm(np.diff(tip,axis=0))
        v=norm(np.diff(tip,n=2,axis=0))
        return float(length.max()),float(v.max())
    largest,jerk=series(t1)
    biggest,before=series(t0)
    # Probe closest approach to the centre of the rib cage and head. Keep
    # these separate from hit detection in w_saber. Neither is a damage test.
    blade=ja_match.path(fighter,result)
    shaft=blade[:,None,:3]+blade[:,None,3:6]*np.linspace(4,40,19)[None,:,None]
    def clearance(bone):
        origin=point(result[:,n[bone]],fighter.rest.joints[n[bone]])
        xyz=origin[:,[1,0,2]]*[-1,1,1]+[0,0,24]
        return float(norm(shaft-xyz[:,None]).min())
    metrics=dict(direction_error=heading,bearing=values[0][0],width=values[1][0],ja_width=limits[1][0],
                 tip_rms=np.sqrt(np.mean(norm(t0-t1)**2)),largest_step=largest,stock_largest_step=biggest,
                 peak_acceleration=jerk,stock_peak_acceleration=before,
                 free_chest=clearance("thoracic"),free_head=clearance("cranium"),
                 reach=q["reach"].max(),hand_error=q["primary_error"].max(),
                 support_error=q["secondary_error"][q["supported"]].max() if q["supported"].any() else 0,
                 rotation_error=q["rotation_error"].max(),
                 shift_entry=norm(t1[0]-t0[0]),shift_exit=norm(t1[-1]-t0[-1]),
                 pelvis_error=np.max(np.abs(standard[:,n["pelvis"]]-result[:,n["pelvis"]])),
                 ankle_error=max(np.max(np.abs(standard[:,n[s+"talus"]]-result[:,n[s+"talus"]])) for s in "rl"))
    return {k:round(float(v),5) for k,v in metrics.items()}
