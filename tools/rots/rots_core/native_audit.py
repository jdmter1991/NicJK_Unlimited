"""Measure native rig sampling against the user's full-rate motion and root.

Use original positions and turns at every 60 Hz tick. The upgraded and previous
readers account for full-rate clips and for a short interval at the end.
Reconstruct interpolated joints as in g2_bonemix.h, before any collision,
IK, speed modifier or multiplayer snapshot. This is a conversion test. Live
movement and the physical reasons for changing it require separate checks.
"""
import argparse
import csv
from pathlib import Path
import re
import zipfile

import numpy as np
from . import ban, bnm, coords, ghoul2, native, native_ends
from .game import Game
from .skeleton import Pose


def samples(skeleton, frames, tracked):
    """Transform just the bones in the requested branches. Input frames can be fractional."""
    return transforms(skeleton, frames, tracked)[..., 3]


def transforms(skeleton, frames, tracked):
    """Attach the verified bind tags to the reconstructed model-space pose."""
    a = ghoul2.sampled_pose(skeleton, frames, tracked)
    return ghoul2.multiply(a, skeleton.base[tracked])


def blade_error(source, shown):
    """Compare +Z from each native hilt, before applying the common root.

    The 40-unit marker is a common lever arm for comparing angular errors.
    It does not replace the authored length, emitter, or collision capsule.
    """
    def axis(pose):
        direction = pose[..., 2]
        magnitude = np.linalg.norm(direction, axis=-1, keepdims=True)
        if not np.all(np.isfinite(magnitude) & (magnitude > 1e-8)):
            raise ValueError("Degenerate native hilt axis")
        return direction / magnitude
    first, second = axis(source), axis(shown)
    turn = np.arctan2(np.linalg.norm(np.cross(first, second), axis=-1),
                      (first * second).sum(axis=-1))
    marker = distance((source[..., 3] - shown[..., 3]) + 40 * (first - second))
    return dict(angle_max_deg=np.degrees(turn).max(), marker40_worst=marker.max(),
                marker40_tick=int(marker.max(axis=1).argmax()))


def phase(clip, step, upgraded):
    t = np.arange(clip.ticks)
    if clip.count == clip.ticks:
        return clip.first + t
    knots = native.sample_ticks(clip.ticks, step, upgraded and clip.count > (clip.ticks + step - 1) // step)
    if len(knots) != clip.count:
        raise ValueError(f"{clip.name} has {clip.count} frames for {len(knots)} sample times")
    return clip.first + np.interp(t, knots, np.arange(len(knots)))


def travel(points, root):
    local = points.copy()
    local[..., 2] += native.FLOOR
    return (local @ root[:, :3, :3]) + root[:, None, 3, :3]


def distance(x):
    return np.linalg.norm(x, axis=-1)


def toe_indices(skeleton):
    """Use both toe pairs on the four-armed rig. All other bodies have one."""
    pattern = ("toe_{}_g",) if "toe_L_g" in skeleton.names else ("toe_01_{}_g", "toe_02_{}_g")
    return [skeleton.names.index(p.format(side)) for p in pattern for side in ("L", "R")]


def residuals(original, played, contact):
    toes = contact.shape[1]
    errors = distance(original - played)
    horizontal = np.diff(played[:, :toes, :2], axis=0)
    drift = distance(horizontal)[contact]
    delta = distance(horizontal - np.diff(original[:, :toes, :2], axis=0))[contact]
    return dict(toe_rms=np.sqrt(np.mean(errors[:, :toes] ** 2)),
                toe_worst=errors[:, :toes].max(), toe_end=errors[-1, :toes].max(),
                grip_end=errors[-1, toes:].max(), grip_worst=errors[:, toes:].max(),
                low_toe_step=drift.mean() if len(drift) else None,
                extra_step_error=delta.mean() if len(delta) else None)


# Include starts, stops, turns, evasions, jump landings and several attack families.
DEFAULT = r"(?:_nav_|_run|_walk|_jump|_dodg|_strafe|_block|_atk_(?:so|fo|fe|sl|fl|sse4|sse5)$)"


def report(game, archive, after, rig, pattern=DEFAULT):
    prefix = "models/players/" + rig.name + "/"
    name = rig.name + ".gla"
    old = ghoul2.SkeletonFile.read(archive.read(prefix + name))
    if after.is_file():
        with zipfile.ZipFile(after) as z:
            patch = z if prefix + name in z.namelist() else archive
            new = ghoul2.SkeletonFile.read(patch.read(prefix + name))
            every, current = native_ends.read_clips(patch.read(prefix + "clips.txt"))
    else:
        new = ghoul2.SkeletonFile.read((after / rig.name / name).read_bytes())
        every, current = native_ends.read_clips((after / rig.name / "clips.txt").read_bytes())
    step, before = native_ends.read_clips(archive.read(prefix + "clips.txt"))
    if (step != every or new.names != old.names or new.parents != old.parents or
            len(before) != len(current) or not np.array_equal(new.base, old.base)):
        raise ValueError("Incompatible skeletons")
    keys = ban.animation_keys(game)
    bone_names = bnm.BoneNames(game.text(bnm.BoneNames.PATH))
    lookup = {}
    for body in rig.bodies:
        for path, record in native.body_bindings(game, body, keys).items():
            lookup.setdefault(native.short(path), (path, record))
    _, _, made = native.build_rig(game, rig, step, only=lambda _: False)
    tracked = toe_indices(new)
    toes = len(tracked)
    tracked.extend(i for i, n in enumerate(new.names) if n.startswith("weapon_"))
    if new.names != made.names or len(tracked) <= toes:
        raise ValueError("Missing grip or inconsistent rig index")
    for a, b in zip(before, current):
        if a.name != b.name or a.ticks != b.ticks:
            raise ValueError("Mismatched clip pair")
        if not re.search(pattern, a.name) or a.name.startswith("cloak/") or a.ticks < 2:
            continue
        path, record = lookup[a.name]
        motion = bnm.Animation(game.read(path), path)
        pose = Pose(made.bones, motion, bone_names, np.arange(motion.ticks), record)
        if motion.ticks != a.ticks:
            raise ValueError(a.name)
        root = coords.matrices(pose.origin)
        full = ghoul2.SkeletonFile("compare", new.names, new.parents, new.base,
                                   made.frames(pose), flags=new.flags)
        sample = np.arange(a.ticks)
        reference = transforms(full, sample, tracked)
        source = travel(reference[..., 3], root)
        absolute = coords.points(pose.world[:, [i - 1 for i in tracked[:toes]], 3, :3])
        if distance(source[:, :toes] - absolute).max() > .1:
            raise ValueError(f"{a.name} root reconstruction differs from source")
        foot = source[:, :toes, 2]
        low = foot <= foot.min(axis=0) + 2.0
        # Screen for low, vertically stable toes. This proxy measures sampling
        # error against the same source interval, without asserting a foot plant.
        contact = low[:-1] & low[1:] & (abs(np.diff(foot, axis=0)) < .8)
        delta = np.diff(root[:, 3, :2], axis=0)
        row = dict(rig=rig.name, clip=a.name, ticks=a.ticks, frames_before=a.count, frames_after=b.count,
                   source_ms=(a.ticks - 1) * 1000 / 60, root_path=distance(delta).sum(),
                   root_speed=distance(delta).mean() * 60, root_forward=-(root[-1, 3, 1] - root[0, 3, 1]),
                   root_left=root[-1, 3, 0] - root[0, 3, 0], low_steps=int(contact.sum()),
                   source_step=residuals(source, source, contact)["low_toe_step"],
                   toe_codec_error=distance(source[:, :toes] - absolute).max())
        for label, model, item, upgraded in (("old", old, a, False), ("new", new, b, True)):
            shown = transforms(model, phase(item, step, upgraded), tracked)
            for key, value in blade_error(reference[:, toes:], shown[:, toes:]).items():
                row[label + "_" + key] = value
            world = travel(shown[..., 3], root)
            for key, value in residuals(source, world, contact).items():
                row[label + "_" + key] = value
        if row["new_grip_end"] > .0001 or row["new_toe_end"] > .0001:
            raise ValueError("Last sample differs in " + a.name)
        yield {key: round(float(value), 6) if isinstance(value, (float, np.floating)) else value
               for key, value in row.items()}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("extracted")
    parser.add_argument("installed", type=Path)
    parser.add_argument("after", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--rig", choices=[r.name for r in native.RIGS])
    parser.add_argument("--pattern", default=DEFAULT)
    parser.add_argument("--cache")
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    game = Game(args.extracted, args.cache)
    from contextlib import closing
    with closing(game), zipfile.ZipFile(args.installed) as archive:
        for rig in native.RIGS:
            if args.rig and rig.name != args.rig:
                continue
            rows = list(report(game, archive, args.after, rig, args.pattern))
            if not rows:
                print(rig.name, "no matching clips", flush=True)
                continue
            with (args.output / (rig.name + ".csv")).open("w", newline="", encoding="utf-8-sig") as f:
                out = csv.DictWriter(f, fieldnames=rows[0].keys())
                out.writeheader()
                out.writerows(rows)
            print(rig.name, len(rows), sum(r["ticks"] for r in rows), "ticks compared", flush=True)


if __name__ == "__main__":
    main()
