"""Reproducible, opt-in endpoint upgrade of installed native animation packs.

The old 30 Hz file samples ticks 0, 2, ... . For an even length clip this
omits the last tick. Most final ticks are duplicate poses, so verify all
of them but ship only changed samples. The new reader recognizes a short
last interval or a full 60 Hz curve by frame count. The optional --curves
pass is for interior keys in the character's joint or lift channels.
Leave rules, bindings and action timing alone.
"""
import argparse
import hashlib
import json
from pathlib import Path
import zipfile

import numpy as np
from . import ghoul2, native
from .game import Game


def digest(data):
    return hashlib.sha256(data).hexdigest()


def read_clips(data):
    rows = [line.split() for line in data.decode().splitlines() if line.strip() and not line.startswith("//")]
    if len(rows[0]) != 2 or rows[0][0] != "step":
        raise ValueError("Missing clip sampling step")
    return int(rows[0][1]), [native.Clip(name, int(first), int(count), int(ticks))
                           for name, first, count, ticks in rows[1:]]


def generate(game, rig, existing, output):
    folder = "models/players/" + rig.name + "/"
    path = folder + rig.name + ".gla"
    old = ghoul2.SkeletonFile.read(existing.read(path))
    step, index = read_clips(existing.read(folder + "clips.txt"))
    if step != 2 or len(index) != len({c.name for c in index}):
        raise ValueError("Expected the released 30 Hz library")
    known = {c.name for c in index}
    new, clips, _ = native.build_rig(game, rig, step, known.__contains__, print, keep_end=True)
    if (new.names != old.names or new.parents != old.parents or new.flags != old.flags or
            not np.array_equal(new.base, old.base) or new.name != old.name or new.scale != old.scale):
        raise ValueError("Rig disagrees with the source archive")
    if len(clips) != len(index):
        raise ValueError("Clip inventory changed")
    extra = []
    compared = 0
    for before, after in zip(index, clips):
        if (before.name != after.name or before.ticks != after.ticks or before.first != compared or
                before.count != len(native.sample_ticks(before.ticks, step))):
            raise ValueError("Clip mismatch " + before.name)
        rows = old.packed[before.first:before.first + before.count]
        packed = new.packed[after.first:after.first + before.count]
        if not np.array_equal(rows, packed):
            raise ValueError(f"{before.name} changed {np.count_nonzero(rows != packed)} packed components")
        compared += before.count
        if after.count != before.count:
            if after.count != before.count + 1 or before.ticks % step:
                raise ValueError("Unexpected endpoint")
            extra.append(after.name)
    if compared != len(old.packed) or len(new.packed) != compared + len(extra):
        raise ValueError("Frame coverage")
    files = {path: new.write(), folder + "clips.txt": native.clips_txt(clips, step).encode(),
             folder + "animation.cfg": native.animation_cfg(rig, clips, step).encode()}
    if not np.array_equal(ghoul2.SkeletonFile.read(files[path]).packed, new.packed):
        raise ValueError("GLA did not round-trip")
    out = output / rig.name
    out.mkdir(exist_ok=True, parents=True)
    for k, v in files.items():
        (out / Path(k).name).write_bytes(v)
    info = dict(rig=rig.name, clips=len(clips), unchanged_frames=compared, new_frames=len(new.packed),
                additions=len(extra), endpoints=extra, old={k: digest(existing.read(k)) for k in files},
                new={k: digest(v) for k, v in files.items()})
    (out / "audit.json").write_text(json.dumps(info, indent=2) + "\n")
    print(rig.name, len(extra), "endpoints", compared, "previous frames matched", flush=True)


def has_interior_keys(track, ticks):
    return any(len(t) and np.any((t < ticks - 1) & (t % 2 != 0))
               for t in (track.rot_t, track.pos_t))


def weapon_detail(animation, bone_names):
    """Report only the weapon slots that need original tick spacing.

    Ghoul2 stores a weapon under the corresponding wrist for the whole
    library. Some paired clips attach that slot to a different wrist or
    the root. Reconstructing the intervening key in the wrong coordinate
    system can send the saber through a spurious arc. The source pose
    supplies the right grip at each tick. Partner slot zero is separate.
    """
    slots = set()
    for slot, track in animation.auxiliary.items():
        if slot not in native.WEAPONS:
            continue
        bone = bone_names[animation.tracks[track.parent].bone]
        if (bone.casefold() != native.WEAPONS[slot][1].casefold()
                or has_interior_keys(track, animation.ticks)):
            slots.add(slot)
    return slots


def has_joint_keys(animation):
    """Does the body contain a key that the regular 30 Hz grid omits?

    Track zero is the gameplay origin, already reproduced separately at
    every game tick. Retain all other authored joints, including the hips.
    A final odd tick is covered independently by the endpoint check.
    """
    return any(has_interior_keys(track, animation.ticks) for track in animation.tracks[1:])


def curve_frames(game, rig, keys, sampling=None):
    """Preserve authored detail between the regular samples.

    Poses computed at 30 Hz can lose interior rotation, translation or
    vertical binding keys. Grip handoffs also require the original ticks.
    The dense cases retain the exact even samples.
    """
    from . import bnm
    from .skeleton import LEAVE_TRANSLATION

    bone_names = bnm.BoneNames(game.text(bnm.BoneNames.PATH))
    bindings = {}
    for body in rig.bodies:
        for path, record in native.body_bindings(game, body, keys).items():
            bindings.setdefault(path, record)
    names = set()
    if sampling is None:
        sampling = {}
    for path, record in bindings.items():
        if path not in sampling:
            animation = bnm.Animation(game.read(path), path)
            sampling[path] = (animation.ticks, animation.root_mode, has_joint_keys(animation),
                              weapon_detail(animation, bone_names))
        ticks, mode, interiors, weapons = sampling[path]
        if ticks < 3:
            continue
        if (interiors or not weapons.isdisjoint(rig.grips) or
                (mode == LEAVE_TRANSLATION and record.curve is not None and
                 has_bends(ticks, record.curve_t, record.curve))):
            names.add(native.short(path))
    if not names:
        return None
    data, clips, _ = native.build_rig(game, rig, step=1, only=names.__contains__)
    full = {c.name: data.packed[c.first:c.first+c.count] for c in clips if c.name in names}
    if set(full) != names:
        raise ValueError("Missing source curve in " + rig.name)
    return data, full


def has_bends(length, times, values):
    """Can a sparse export reconstruct every interior height key?"""
    t = np.arange(1, length - 1, 2)
    height = lambda at: np.interp(at, times, values)
    return bool(np.any(np.abs(height(t) - (height(t - 1) + height(t + 1)) * .5) > 1e-6))


def verify_full(old, full, ticks, step):
    knots = native.sample_ticks(ticks, step, True)
    if len(full) != ticks or not np.array_equal(old, full[knots]):
        raise ValueError("Resampling changed an existing key")
    return full


def compact(existing, rig, files, dense=None):
    """Emit a GLA only for changed tails or curves that need denser sampling.

    The majority of assets end in a duplicate key. Keep those clips byte for
    byte and do not touch the rig's original archive when all tails are still.
    """
    prefix = "models/players/" + rig.name + "/"
    path, index = prefix + rig.name + ".gla", prefix + "clips.txt"
    step, old = read_clips(existing.read(index))
    other, new = read_clips(files[index])
    source = ghoul2.SkeletonFile.read(existing.read(path))
    library = ghoul2.SkeletonFile.read(files[path])
    if (other != step or step != 2 or len(old) != len(new)
            or source.names != library.names or source.parents != library.parents
            or source.flags != library.flags or not np.array_equal(source.base, library.base)):
        raise ValueError("Cannot compact an unrelated library")
    kept, repeated, offsets, values = [], [], [], []
    precise, additions = {}, {}
    if dense is not None:
        other_rig, precise = dense
        if (source.names != other_rig.names or source.parents != other_rig.parents or
                source.flags != other_rig.flags or not np.array_equal(source.base, other_rig.base)):
            raise ValueError("Full rate frames have a different rig")
    total = 0
    for a, b in zip(old, new):
        old_rows = source.packed[a.first:a.first + a.count]
        rows = library.packed[b.first:b.first + b.count]
        if (a.name != b.name or a.ticks != b.ticks or b.count != len(native.sample_ticks(b.ticks, step, True))
                or a.count != len(native.sample_ticks(a.ticks, step)) or not np.array_equal(old_rows, rows[:a.count])):
            raise ValueError("Unverified clip " + b.name)
        if b.name in precise:
            rows = verify_full(rows, precise[b.name], b.ticks, step)
            additions[b.name] = len(rows) - a.count
        elif b.count > a.count:
            if np.array_equal(rows[-1], rows[-2]):
                repeated.append(b.name)
                rows = rows[:-1]
            else:
                kept.append(b.name)
        offsets.append(native.Clip(b.name, total, len(rows), b.ticks))
        total += len(rows)
        values.append(rows)
    changed = {}
    previous = len(source.packed)
    if set(additions) != set(precise):
        raise ValueError("Curve is not in this library")
    if kept or additions:
        source.packed = np.concatenate(values)
        if total > native.MOST_FRAMES or total != previous + len(kept) + sum(additions.values()):
            raise ValueError("Unexpected frame count")
        raw = source.write()
        if not np.array_equal(ghoul2.SkeletonFile.read(raw).packed, source.packed):
            raise ValueError("Compact rig did not decode losslessly")
        changed = {path: raw, index: native.clips_txt(offsets, step).encode(),
                   prefix + "animation.cfg": native.animation_cfg(rig, offsets, step).encode()}
    return changed, dict(rig=rig.name, examined=len(offsets), original_frames=previous, full_rate=additions,
                         emitted_frames=total, extra_ticks=kept, identical_keys_omitted=len(repeated),
                         source={k: digest(existing.read(k)) for k in files},
                         emitted={k: digest(v) for k, v in changed.items()})


def combine(existing, out, target, game=None):
    from . import ban
    keys = ban.animation_keys(game) if game else None
    info, blobs, sampling = [], {}, {}
    for rig in native.RIGS:
        folder = out / rig.name
        meta = json.loads((folder / "audit.json").read_text())
        checked = {}
        for k, sha in meta["new"].items():
            data = (folder / Path(k).name).read_bytes()
            if digest(data) != sha or digest(existing.read(k)) != meta["old"][k]:
                raise ValueError("Inputs changed " + k)
            checked[k] = data
        dense = curve_frames(game, rig, keys, sampling) if game else None
        overlay, summary = compact(existing, rig, checked, dense)
        info.append(summary)
        blobs.update(overlay)
    if not blobs:
        raise ValueError("No motion changes to export")
    if target.exists() or target.with_suffix(".json").exists():
        raise FileExistsError(target)
    target.parent.mkdir(exist_ok=True, parents=True)
    with zipfile.ZipFile(target, "x") as archive:
        for name in sorted(blobs):
            archive.writestr(zipfile.ZipInfo(name, (2026, 12, 26, 0, 0, 0)), blobs[name], zipfile.ZIP_DEFLATED)
    with zipfile.ZipFile(target) as built:
        if built.testzip():
            raise ValueError("Zip validation failed")
    target.with_suffix(".json").write_text(json.dumps(dict(rigs=info, sha256=digest(target.read_bytes())), indent=2) + "\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("extracted")
    parser.add_argument("installed", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument("--rig", choices=[r.name for r in native.RIGS])
    parser.add_argument("--cache")
    parser.add_argument("--pack", type=Path, help="assemble the nine checked outputs only")
    parser.add_argument("--curves", action="store_true", help="preserve interior joint and vertical binding keys")
    a = parser.parse_args()
    if a.curves and not a.pack:
        parser.error("--curves is used when combining with --pack")
    with zipfile.ZipFile(a.installed) as existing:
        if a.pack:
            if a.pack.resolve() == a.installed.resolve():
                raise ValueError("Do not overwrite the source library")
            if a.curves:
                game = Game(a.extracted, a.cache)
                try:
                    combine(existing, a.out, a.pack, game)
                finally:
                    game.close()
            else:
                combine(existing, a.out, a.pack)
        else:
            game = Game(a.extracted, a.cache)
            try:
                for rig in native.RIGS:
                    if not a.rig or rig.name == a.rig:
                        generate(game, rig, existing, a.out)
            finally:
                game.close()


if __name__ == "__main__":
    main()
