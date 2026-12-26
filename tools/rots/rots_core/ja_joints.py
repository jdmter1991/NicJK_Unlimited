"""Inspect the actual packed JA motion, including quarter frames and seams.

Report joint angles relative to the stock rig. A distance to the closest
stock pose is a comparison, not a medical range-of-motion threshold.
"""
import argparse
import csv
import json
from pathlib import Path

import numpy as np

from . import ja, ja_arms, ja_match, ja_mesh, ja_paths, scene


def norm(v):
    return np.linalg.norm(v, axis=-1)


def rotation(matrix):
    """Remove scale from the stock linear mix for angle comparisons only."""
    a, _, b = np.linalg.svd(matrix)
    a[..., -1] *= np.linalg.det(a @ b)[..., None]
    return a @ b


def joint(first, last):
    return rotation(first.swapaxes(-1, -2) @ last)


def degrees(cos):
    return np.degrees(np.arccos(np.clip(cos, -1.0, 1.0)))


def angle(rot):
    return degrees((np.trace(rot, axis1=-2, axis2=-1) - 1) * .5)


def separation(a, b):
    """SO(3) geodesic distance to the closest authored reference orientation."""
    dots = a.reshape(-1, 9) @ b.reshape(-1, 9).T
    return degrees((dots.max(axis=-1) - 1) * .5)


def palm_direction(palm, blade):
    """Hilt direction in palm space. Ignore the prop's free axial roll."""
    if np.any(norm(blade) < 1.e-6):
        raise ValueError("Degenerate saber axis")
    return np.einsum("fji,fj->fi", rotation(palm), ja_arms.safe_unit(blade))


def describe(skeleton, palms, sample):
    n = skeleton.number
    joints = skeleton.joints + scene.FLOOR
    pose = sample["matrices"].astype(float)
    bolt = sample["weapon"].astype(float)
    xyz = lambda name: ja_arms.point(pose[:, n[name]], joints[n[name]])
    rot = lambda name: pose[:, n[name], :, :3]
    axes = {"chest": joint(rot("pelvis"), rot("thoracic"))}
    elbow = {}
    locations = {}
    offsets = []
    for side in "rl":
        sh, mid, hand = [xyz(side + suffix) for suffix in ("humerus", "radius", "hand")]
        a = ja_arms.safe_unit(mid - sh)
        b = ja_arms.safe_unit(hand - mid)
        elbow[side] = degrees((a * b).sum(-1))
        axes[side] = joint(rot(side + "radius"), rot(side + "hand"))
        locations[side] = ja_arms.point(pose[:, n[side + "hand"]], palms[side][:, 3] + scene.FLOOR)
        for parent, suffix in (("thoracic", "clavical"), (side + "clavical", "humerus"),
                               (side + "humerus", "radius"), (side + "radius", "hand")):
            child = side + suffix
            offsets.append(norm(xyz(child) - ja_arms.point(pose[:, n[parent]], joints[n[child]])))
    axes["grip"] = palm_direction(rot("rhand"), bolt[:, :, 2])
    direction = ja_arms.safe_unit(bolt[:, :, 2])
    delta = locations["r"] - bolt[:, :, 3]
    grip = norm(delta - (direction * delta).sum(1, keepdims=True) * direction)
    tip = ja_match.tip(ja_paths.path(sample.get("emitter", bolt)))
    return dict(axes=axes, elbows=elbow, grip=grip, anchor=np.maximum.reduce(offsets), tip=tip)


def inspect(body, reference, typical, stride):
    metrics = dict(primary_lateral_max=body["grip"].max(), joint_gap_max=body["anchor"].max())
    for key, name in (("r", "right_wrist"), ("l", "left_wrist"), ("chest", "spine")):
        r = body["axes"][key]
        diff = separation(r, typical[key])
        step = angle(r[1:] @ r[:-1].swapaxes(-1, -2))
        metrics[name + "_off_deg"] = np.max(diff)
        metrics[name + "_turn_deg"] = np.max(angle(r))
        metrics[name + "_step_deg"] = np.max(step)
        metrics[name + "_worst_phase"] = np.argmax(diff) / (len(r) - 1)
    if "grip" in typical:
        grip = degrees((body["axes"]["grip"] @ typical["grip"].T).max(axis=1))
        metrics["palm_axis_off_deg"] = np.max(grip)
        metrics["palm_axis_worst_phase"] = np.argmax(grip) / (len(grip) - 1)
    for side, name in (("r", "right"), ("l", "left")):
        bend = body["elbows"][side]
        metrics[name + "_elbow_min_deg"] = np.min(bend)
        metrics[name + "_elbow_max_deg"] = np.max(bend)
    a, b = body["tip"], reference["tip"]
    for end, points, baseline in (("entry", a, b), ("exit", a[::-1], b[::-1])):
        metrics[end + "_delta"] = norm(points[0] - baseline[0])
        d = points[stride] - points[0]
        ref = baseline[stride] - baseline[0]
        metrics[end + "_step_delta"] = norm(d - ref)
        if min(norm(d), norm(ref)) > .0001:
            metrics[end + "_step_turn_deg"] = degrees(np.dot(d, ref) / (norm(d) * norm(ref)))
        else:
            metrics[end + "_step_turn_deg"] = 0.0
    if not all(np.isfinite(v) for v in metrics.values()):
        raise ValueError("Invalid joint sample")
    return {k: round(float(v), 5) for k, v in metrics.items()}

def report(base, catalog, clips):
    skeleton = base.humanoid()
    palms = ja_mesh.skin(base, "kyle")[3]
    originals = {p["id"]: describe(skeleton, palms, ja_mesh.decode(clips["ja/" + p["id"]]))
                 for p in catalog["slots"]}
    typical = {key: np.concatenate([original["axes"][key] for original in originals.values()])
               for key in ("r", "l", "chest", "grip")}
    for p in catalog["slots"]:
        key = p["id"]
        stock = originals[key]
        old = p["current"]
        entries = [("stock", "ja/" + key, key),
                   ("previous", old["library"] + "/" + key, old["source"])]
        entries.extend((c["role"], c["id"], c["source"]) for c in p["candidates"])
        for role, name, source in entries:
            body = stock if role == "stock" else describe(skeleton, palms, ja_mesh.decode(clips[name]))
            result = inspect(body, stock, typical, catalog["subdivisions"])
            yield dict(slot=key, id=name, role=role, source=source, **result)


def emit(base, folder):
    catalog = json.loads((folder / "catalog.json").read_text(encoding="utf-8-sig"))
    clips = json.loads((folder / "material.json").read_text(encoding="utf-8-sig"))["clips"]
    results = list(report(base, catalog, clips))
    with (folder / "joints.csv").open("w", newline="", encoding="utf-8-sig") as file:
        table = csv.DictWriter(file, results[0].keys())
        table.writeheader()
        table.writerows(results)
    print(len(results), "motions inspected for joint and seam differences")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("base", type=Path)
    parser.add_argument("folder", type=Path)
    args = parser.parse_args()
    base = ja.JaBase(str(args.base))
    try:
        emit(base, args.folder)
    finally:
        base.close()
