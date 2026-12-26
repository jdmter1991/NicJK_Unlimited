"""Grievous stride clearance study. Never write into a source rig or model.

Read the converted keys and the matching user-supplied root path. Reconstruct
the weighted lower limb from the skin and measure the same material across
each adjacent pair. The candidate can change only hip, knee and ankle curves
of grievous_nav_run. No scripts, times, root paths, hit volumes or other clips
are authored here. The optional overlay is for isolated development play.
"""
import argparse
from copy import copy
import csv
import hashlib
import json
from pathlib import Path
import re
import zipfile

import numpy as np

from . import ban, bnm, coords, ghoul2, ja_arms, ja_rest, native, native_audit, native_ends, scene
from .game import Game
from .skeleton import Pose

RIG = "rots_rig_grievous"
MODEL = "rots_grievous"
STRIDE = "grievous/grievous_nav_run"
ROOT = f"models/players/{RIG}/"
GLA = ROOT + RIG + ".gla"
JOINTS = ("hip", "knee", "ankle")
SECTIONS = ("ankle", "foot", "heel", "toe")
LIMITS = (.25, .50, .75, 1., 1.5, 2.)


def digest(data):
    return hashlib.sha256(data).hexdigest()


def foot_vertices(model, skin, side, frames):
    """Include both toe and heel chains. Join split UV seams only once."""
    foot = [i for i, n in enumerate(model.names)
            if n.split("_")[0] in SECTIONS and f"_{side}_" in n]
    parts = [s.lods[0] for s in skin.surfaces if s.lods and not s.flags]
    if not foot or not parts:
        raise ValueError(f"No foot geometry on {side}")
    take = [(p, (np.isin(p.bones, foot) * p.weights).sum(axis=1) > .65) for p in parts]
    bones, weights, xyz = [np.concatenate([getattr(p, key)[i] for p, i in take])
                           for key in ("bones", "weights", "places")]
    if not len(xyz):
        raise ValueError(f"No weighted vertices on {side}")
    ids = np.unique(xyz.round(4), axis=0, return_index=True)[1]
    bones, weights, xyz = bones[ids], weights[ids], xyz[ids]
    tracked, inv = np.unique(bones, return_inverse=True)
    matrices = ghoul2.sampled_pose(model, frames, tracked.tolist())
    return np.einsum("tvkij,vj,vk->tvi", matrices[:, inv.reshape(bones.shape)],
                     np.column_stack((xyz, np.ones(len(xyz)))), weights)


def analyze(points):
    """Return sole height and common low-material displacement on each interval."""
    if points.ndim != 3 or points.shape[2] != 3 or not points.shape[1] or not np.isfinite(points).all():
        raise ValueError("Invalid skin trajectory")
    height = points[:, :, 2]
    # A vertex on the other side of a rolling foot can be the new minimum.
    # Require the same material to be low in both pictures of an interval.
    common = np.maximum(height[1:], height[:-1])
    floor = common.min(axis=1)
    weights = np.maximum(0., floor[:, None] + .30 - common)
    weights /= weights.sum(axis=1, keepdims=True)
    delta = (weights[:, :, None] * np.diff(points, axis=0)).sum(axis=1)
    return height.min(axis=1), floor, np.linalg.norm(delta[:, :2], axis=1)


def clearance(foot, opposite, speed):
    """Profile for this one run, calibrated on the extracted full-rate poses.

    Only the faster, swinging foot may rise when the other sole is close
    to the ground. Use .55 units as the support threshold, and .75 as a
    clearance target before smoothing. The 1.25 gain compensates for the
    reduction at the release. Small lifts below .25 are left alone.
    """
    def centered(v):
        return np.r_[v[0], .5 * (v[1:] + v[:-1]), v[-1]]
    h, _, step = analyze(foot)
    other, _, alt = analyze(opposite)
    swing = centered(step)
    permit = (swing > centered(alt)) & (other < .55)
    want = np.clip(swing / speed, 0., 1.) * np.maximum(.75 - h, 0.) * permit
    filtered = np.convolve(np.minimum(want, 2.4), np.array([1., 4., 6., 4., 1.]) / 16., "same")
    rise = 1.25 * filtered[::2]
    rise[rise < .25] = 0.
    rise[[0, -1]] = 0.
    return rise


def distance(v):
    return np.linalg.norm(v, axis=-1)


def target_offset(hip, knee, ankle, up):
    """Leave a nearly extended knee close to its original extension."""
    d = ankle - hip
    radius = distance(d[:, :2])
    if np.any(radius < .0001):
        radius = np.maximum(radius, .0001)
    upper = ja_arms.safe_unit(knee - hip)
    lower = ja_arms.safe_unit(ankle - knee)
    bend = np.rad2deg(np.arccos(np.clip((upper * lower).sum(axis=1), -1, 1)))
    spread = np.sqrt(np.maximum(radius**2 - d[:, 2]*2*up - up**2, 0.)) - radius
    # From 30 degrees of bend to 5 degrees, favor maintaining extension.
    # Limit the in-plane adjustment to half a game unit on this claw.
    weight = np.clip((30. - bend) / 25., 0., 1.)
    shift = d[:, :2] / radius[:, None] * (np.clip(spread, 0., .5) * weight)[:, None]
    return np.column_stack((shift, up))


def angles(rotation):
    cosine = (np.trace(rotation, axis1=-2, axis2=-1) - 1.) * .5
    return np.rad2deg(np.arccos(np.clip(cosine, -1., 1.)))

def move_leg(model, side, up):
    """Solve two fixed-length links with the original knee as the pole."""
    joint = [model.names.index(f"{name}_{side}_g") for name in JOINTS]
    upper, lower, end = joint
    parent = model.parents[upper]
    if parent < 0 or model.parents[lower] != upper or model.parents[end] != lower:
        raise ValueError(f"Unexpected {side} leg hierarchy")
    if len(up) != len(model.packed) or up[0] or up[-1] or not np.isfinite(up).all() or np.any(up < 0.):
        raise ValueError("Invalid lift or altered loop boundary")
    times = np.flatnonzero(up > 0)
    if not len(times):
        return {}
    stack = ghoul2.sampled_pose(model, times, [parent] + joint)
    pos = ghoul2.multiply(stack[:, 1:], model.base[joint])[..., 3]
    hip, knee, ankle = pos.transpose(1, 0, 2)
    a, b = ja_arms.length(knee - hip), ja_arms.length(ankle - knee)
    shift = target_offset(hip, knee, ankle, up[times])
    target = ankle + shift
    reach = ja_arms.length(target - hip)
    if (reach >= a+b).any() or (reach <= abs(a-b)).any():
        raise ValueError("Ankle correction would stretch or invert a leg")
    next_knee = ja_arms.elbow_at(hip, target, knee, a, b)
    thigh = ja_rest.shortest_turn(knee - hip, next_knee - hip)
    shin = ja_rest.shortest_turn(ankle - knee, target - next_knee)
    above = stack[:, 0]
    # Preserve foot orientation. Only the three local rows are repacked.
    chain = ((upper, thigh, hip, hip), (lower, shin, knee, next_knee), (end, np.eye(3), ankle, target))
    for i, (bone, turn, old, new) in enumerate(chain):
        world = stack[:, i+1].copy()
        world[..., :3] = turn @ world[..., :3]
        world[..., 3] = new + (turn @ (world[..., 3] - old)[..., None])[..., 0]
        model.packed[times, bone] = ghoul2.pack(ghoul2.multiply(ghoul2.invert(above), world))
        above = ghoul2.multiply(above, ghoul2.unpack(model.packed[times, bone]))
    residual = distance(ghoul2.multiply(above, model.base[end])[..., 3] - target)
    return dict(ticks=(2 * times).tolist(), vertical=up[times].tolist(),
                ankle_shift=float(distance(shift).max()), hip_turn=float(angles(thigh).max()),
                shin_turn=float(angles(shin).max()), bend_change=float(angles(thigh.swapaxes(1, 2) @ shin).max()),
                packed_error=float(residual.max()))


def source_for(game, rig):
    keys = ban.animation_keys(game)
    bone_names = bnm.BoneNames(game.text(bnm.BoneNames.PATH))
    path, record = next((p, rec) for body in rig.bodies
                        for p, rec in native.body_bindings(game, body, keys).items() if native.short(p) == STRIDE)
    _, _, made = native.build_rig(game, rig, 2, only=lambda _: False)
    motion = bnm.Animation(game.read(path), path)
    pose = Pose(made.bones, motion, bone_names, np.arange(motion.ticks), record)
    return made.frames(pose), coords.matrices(pose.origin)


def lifted(source, current, mesh, root):
    if (len(root) != 41 or len(current.packed) != 21 or source.packed.shape[0] != 41
            or not np.array_equal(source.packed[::2], current.packed)):
        raise ValueError("The installed stride does not match the extracted source keys")
    speed = distance(np.diff(root[:, 3, :2], axis=0)).mean()
    if not np.isfinite(speed) or speed <= 0.:
        raise ValueError("Expected advancing root")
    points = {k: native_audit.travel(foot_vertices(source, mesh, k, np.arange(len(root))), root)
              for k in ("L", "R")}
    trial = copy(current)
    trial.packed = current.packed.copy()
    stats = {}
    for leg, other in (("L", "R"), ("R", "L")):
        stats[leg] = move_leg(trial, leg, clearance(points[leg], points[other], speed))
        if (not stats[leg] or stats[leg]["ankle_shift"] > 2. or stats[leg]["bend_change"] > 6.
                or stats[leg]["packed_error"] > .03):
            raise ValueError(f"Re-evaluate the {leg} foot adjustment")
    changed = np.any(current.packed != trial.packed, axis=2)
    allowed = {f"{joint}_{side}_g" for joint in JOINTS for side in "LR"}
    names = {trial.names[i] for i in np.flatnonzero(changed.any(axis=0))}
    if names != allowed or changed[[0, -1]].any():
        raise ValueError("The trial touched another part or a loop seam")
    stats["number_of_keys"] = int(changed.any(axis=1).sum())
    return trial, stats


def evaluate(model, mesh, root, label):
    samples, feet = [], {}
    for side in ("L", "R"):
        frames = .5 * np.arange(len(root))
        pts = native_audit.travel(foot_vertices(model, mesh, side, frames), root)
        height, low, travel = analyze(pts)
        feet[side] = dict(height=height, low=low, travel=travel,
                          points=pts[np.arange(len(root)), np.argmin(pts[:, :, 2], axis=1)])
        for tick, (floor, step) in enumerate(zip(low, travel)):
            samples.append(dict(variant=label, side=side, tick=tick, min_z=height[tick],
                                shared_height=floor, travel=step))
    curve = []
    for z in LIMITS:
        values = [r["travel"] for r in samples if r["shared_height"] < z]
        curve.append(dict(ceiling=z, intervals=len(values), distance=float(sum(values)), peak=float(max(values, default=0))))
    lowest = np.minimum(feet["L"]["height"], feet["R"]["height"])
    summary = dict(highest_support=float(lowest.max()), distances=curve)
    return feet, samples, summary

def viewer(models, mesh, root, skin, library, output):
    import base64
    import zlib

    def encode(data):
        return base64.b64encode(zlib.compress(data, 3)).decode("ascii")

    off = (root[0, 3, :3] + root[-1, 3, :3]) / 2
    off[2] = 0.
    ways = []
    for model, feet in models:
        pose = ghoul2.sampled_pose(model, np.arange(len(root)) * .5)
        pose[..., 3] += scene.FLOOR
        pose = root[:, None, :3, :3].swapaxes(-2, -1) @ pose
        pose[..., 3] += root[:, None, 3, :3] - off - pose[..., :3] @ scene.FLOOR
        data = encode(scene._clip(STRIDE, pose, (len(root)-1) / 60.))
        marks = {leg: dict(point=(f["points"] - off).round(4).tolist(),
                           movement=f["travel"].round(4).tolist(), floor=f["low"].round(4).tolist())
                 for leg, f in feet.items()}
        ways.append(dict(data=data, marks=marks))
    first = models[0][0]
    parts, images = [], {}
    for part, key, cut, section in scene.skin_of(mesh, skin, {}):
        if key not in images:
            ref = re.sub(r"(_shine_\d+|_holes)?_two$", "", key) + ".png"
            if not ref.startswith(f"models/players/{MODEL}/") or ".." in ref:
                raise ValueError(f"Unexpected skin {key}")
            images[key] = "data:image/png;base64," + base64.b64encode(library.read(ref)).decode("ascii")
        parts.append((part, key, cut or "_holes" in key, section))
    body = encode(scene._model("Grievous", parts, first.names, first.parents, first.base[..., 3] + scene.FLOOR))
    record = dict(body=body, images=images, track=(root[:, 3, :3] - off).round(5).tolist(), ways=ways)
    payload = json.dumps(record, separators=(",", ":"), allow_nan=False).replace("<", "\\u003c")
    web = Path(__file__).parent / "web"
    html = (web / "claws.html").read_text(encoding="utf-8")
    view = (web / "view.js").read_text(encoding="utf-8").replace("export ", "")
    logic = (web / "claws.js").read_text(encoding="utf-8")
    page = html.replace("/*VIEW*/", view).replace("/*APP*/", logic).replace("/*PAYLOAD*/", payload)
    (output / "Grievous stride.html").write_text(page, encoding="utf-8")


def export(archive, file, clip, trial, output):
    """Emit the changed four-arm rig and its unchanged companion index only."""
    a, b = clip.first, clip.first + clip.count
    payload = {ROOT + key: archive.read(ROOT + key) for key in ("clips.txt", "animation.cfg")}
    patched = copy(file)
    patched.packed = file.packed.copy()
    patched.packed[a:b] = trial.packed
    payload[GLA] = patched.write()
    checked = ghoul2.SkeletonFile.read(payload[GLA])
    if (not np.array_equal(checked.packed, patched.packed) or not np.array_equal(checked.base, file.base)
            or checked.flags != file.flags or checked.names != file.names or checked.parents != file.parents
            or checked.scale != file.scale):
        raise ValueError("The rebuilt GLA failed its round trip")
    result = output / "zzzz_grievous_stride_development.pk3"
    with zipfile.ZipFile(result, "x") as z:
        for name in sorted(payload):
            z.writestr(zipfile.ZipInfo(name, (2026, 12, 26, 0, 0, 0)), payload[name], zipfile.ZIP_DEFLATED)
    with zipfile.ZipFile(result) as z:
        if z.testzip() or any(z.read(name) != value for name, value in payload.items()):
            raise ValueError("Invalid stride pack")
    return dict(emitted={k: digest(v) for k, v in payload.items()}, pack=digest(result.read_bytes()))


def build(game, rig_archive, body_archive, output, pack=False):
    if output.exists() and any(output.iterdir()):
        raise FileExistsError("Choose an empty development output directory")
    raw = rig_archive.read(GLA)
    file = ghoul2.SkeletonFile.read(raw)
    step, clips = native_ends.read_clips(rig_archive.read(ROOT + "clips.txt"))
    clip, = (c for c in clips if c.name == STRIDE)
    first, end = clip.first, clip.first + clip.count
    if (step != 2 or clip.ticks != 41 or clip.count != 21 or first < 0 or end > len(file.packed)
            or any(c is not clip and c.first < end and c.first + c.count > first for c in clips)):
        raise ValueError("Unexpected stride window or overlapping clips")
    folder = f"models/players/{MODEL}/"
    body_bytes = body_archive.read(folder + "model.glm")
    mesh = ghoul2.ModelFile(body_bytes)
    skin = body_archive.read(folder + "model_default.skin").decode("latin1")
    if mesh.skeleton != ROOT + RIG or mesh.bone_count != len(file.names):
        raise ValueError("Model uses a different skeleton")
    original, source = copy(file), copy(file)
    original.packed = file.packed[first:end]
    source.packed, root = source_for(game, next(r for r in native.RIGS if r.name == RIG))
    trial, joint_report = lifted(source, original, mesh, root)
    report = dict(clip=STRIDE, first=first, rig=digest(raw), body=digest(body_bytes),
                  original=digest(original.packed.tobytes()), trial=digest(trial.packed.tobytes()),
                  changes=joint_report, root_travel=float(distance(np.diff(root[:, 3, :2], axis=0)).sum()))
    rows, models = [], []
    for label, model in (("before", original), ("after", trial)):
        feet, samples, report[label] = evaluate(model, mesh, root, label)
        rows.extend(samples)
        models.append((model, feet))
    if report["after"]["highest_support"] > .25:
        raise ValueError("The trial left a gap under both feet")
    for a, b in zip(report["before"]["distances"], report["after"]["distances"]):
        if a["ceiling"] <= 1. and b["distance"] >= a["distance"]:
            raise ValueError("No improvement in the near-floor movement check")
    output.mkdir(exist_ok=True, parents=True)
    viewer(models, mesh, root, skin, body_archive, output)
    if pack:
        report.update(export(rig_archive, file, clip, trial, output))
    with (output / "sweep.csv").open("w", newline="", encoding="utf-8-sig") as file:
        w = csv.DictWriter(file, rows[0])
        w.writeheader()
        w.writerows(rows)
    (output / "stride.json").write_text(json.dumps(report, indent=2, allow_nan=False), encoding="utf-8")
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("extracted")
    parser.add_argument("rig", type=Path, help="Animation archive used for the development rig")
    parser.add_argument("models", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--cache")
    parser.add_argument("--experiment", action="store_true", help="Also write a separate development PK3")
    args = parser.parse_args()
    game = Game(args.extracted, args.cache)
    try:
        with zipfile.ZipFile(args.rig) as clip_file, zipfile.ZipFile(args.models) as body_file:
            report = build(game, clip_file, body_file, args.output, args.experiment)
        print(report["clip"], report["changes"]["number_of_keys"], "edited keys")
    finally:
        game.close()


if __name__ == "__main__":
    main()
