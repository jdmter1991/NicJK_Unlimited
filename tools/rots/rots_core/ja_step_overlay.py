"""Layer calibrated ground contacts on a verified JA restoration archive.

Read only the two user-supplied input packs and the extracted source assets.
Use after restore_specials --exact-ja. Keep both inputs below this overlay.
"""
import argparse
import csv
import hashlib
import json
from pathlib import Path
import struct
import zipfile

import numpy as np

from . import ghoul2, ja, ja_gait, ja_root, ja_floor
from .game import Game


def digest(path):
    with path.open("rb") as file:
        return hashlib.file_digest(file, "sha256").hexdigest()


def replace_rows(raw, before, updates):
    """Retain all existing bone definitions and every unrelated frame index."""
    _, total, start, bones, pool, _, end = struct.unpack_from("<f6i", raw, 72)
    if end != len(raw) or (end - pool) % 14 or total != len(before.packed):
        raise ValueError("Invalid animation dictionary")
    if len(before.names) != bones:
        raise ValueError("Bone count differs")
    table = (end - pool) // 14
    original = np.frombuffer(raw, "<u2", table * 7, pool).reshape(-1, 7)
    buffer = bytearray(raw)
    expected = before.packed.copy()
    changes = {}
    seen = set()
    for first, replacement in sorted(updates.items()):
        stop = first + len(replacement)
        if first < 0 or stop > total or replacement.shape != (stop - first, bones, 7):
            raise ValueError("Invalid replacement range")
        active = set(range(first, stop))
        if not active.isdisjoint(seen):
            raise ValueError("Overlapping motions")
        seen.update(active)
        for i, row in enumerate(replacement.reshape(-1, 7)):
            index = start + (first * bones + i) * 3
            slot = int.from_bytes(raw[index:index + 3], "little")
            if np.array_equal(original[slot], row):
                continue
            data = row.astype("<u2", copy=False).tobytes()
            if data not in changes:
                changes[data] = table + len(changes)
                buffer.extend(data)
            buffer[index:index + 3] = changes[data].to_bytes(3, "little")
        expected[first:stop] = replacement
    struct.pack_into("<i", buffer, 96, len(buffer))
    result = ghoul2.SkeletonFile.read(buffer)
    if (result.flags != before.flags or result.names != before.names or result.parents != before.parents
            or not np.array_equal(result.packed, expected) or not np.array_equal(result.base, before.base)):
        raise ValueError("Unrelated motion changed")
    return bytes(buffer), result


def sections(text, label, updates):
    """Replace only the named variable-length records in a text table."""
    rows = text.splitlines()
    out, seen = [], set()
    i = 0
    while i < len(rows):
        words = rows[i].split("//")[0].split()
        if len(words) >= 4 and words[0] == label and words[1] in updates:
            name = words[1]
            if name in seen:
                raise ValueError("Duplicate reference " + name)
            seen.add(name)
            i += int(words[3]) + 1
            out.extend(updates[name])
            continue
        out.append(rows[i])
        i += 1
    if seen != set(updates):
        raise ValueError("Missing source tracks " + repr(set(updates) - seen))
    return "\n".join(out) + "\n"


def event_rows(text):
    for line in text.splitlines():
        words = line.split("//")[0].split()
        if len(words) > 3 and words[1] == "AEV_FOOTSTEP":
            yield words[0], int(words[2]), words[3].lower()


def events_in_range(text, cfg, first, count):
    # BG_ParseAnimationEvtBlock adds the offset directly to firstFrame,
    # then overwrites another cue of the same type at the same GLA frame.
    events = {}
    for key, offset, side in event_rows(text):
        if key in cfg:
            index = cfg[key][0] + offset
            if first <= index < first + count:
                events[index - first] = side
    return sorted(events.items())


def annotate(text, updates):
    result, lower, wrote = [], False, False
    for line in text.splitlines():
        words = line.split("//")[0].split()
        if words and words[0] == "LOWEREVENTS":
            lower = True
        if lower and len(words) > 1 and words[0] in updates and words[1] == "AEV_FOOTSTEP":
            continue
        if lower and words and words[0] == "}":
            if wrote:
                raise ValueError("Multiple lower event blocks")
            for key, steps in sorted(updates.items()):
                for frame, sound in steps:
                    result.append(f"\t{key} AEV_FOOTSTEP {frame} {sound} 0")
            lower, wrote = False, True
        result.append(line)
    if not wrote:
        raise ValueError("No lower event block")
    return "\n".join(result) + "\n"

def brute_loops(base, source, old, folder, data, model, cfg, chosen):
    fighter = ja.Fighter(source, base, "brute")
    identifiers = {k: v for k, v in chosen.items() if v["clip"].startswith("jedib_")}
    clips = sorted({v["clip"] for v in identifiers.values()})
    if set(clips) != {"jedib_nav_walk", "jedib_nav_run", "jedib_nav_altstalkf"}:
        raise ValueError("Unexpected Brute stride list")
    lengths = {}
    for line in old.read(folder + "clips.txt").decode("latin1").splitlines():
        words = line.split()
        if words and words[0] in clips:
            lengths[words[0]] = tuple(map(int, words[1:4]))
    rows, tracks, paths, files, info = {}, {}, {}, {}, {}
    pelvis = model.names.index("pelvis")
    turns = old.read(folder + "hips.cfg").decode("latin1").split()
    # The integration pack appends SWTOR casts after the last JA hip entry.
    # This table covers the original converted rig, including all our loops.
    hip_count = len(turns) - 3
    if (turns[:3] != ["hips", "1", str(hip_count)] or hip_count > len(model.packed)
            or any(a + b > hip_count for a, b, _ in lengths.values())):
        raise ValueError("Missing or short hip table")
    changed = False
    for name in clips:
        first, length, ticks = lengths[name]
        clip = fighter.convert(name)
        if (len(clip.frames), clip.ticks) != (length, ticks):
            raise ValueError("Source length changed " + name)
        bound = {n for n, (a, b, _, _) in cfg.items() if a < first + length and first < a + b}
        if bound != {n for n, e in identifiers.items() if e["clip"] == name}:
            raise ValueError("Another animation uses this span " + repr(bound))
        lift = ja_gait.center_walk(fighter, clip)
        tilt = ja_floor.tilt_blades(fighter, clip)
        rows[first] = clip.frames
        info[name] = dict(start=first, count=length, scale=fighter._size("jdbrute_b"),
                          source=fighter.paths[name], source_sha256=hashlib.sha256(source.read(fighter.paths[name])).hexdigest(),
                          lift=lift, tilt=tilt, stride=float(np.linalg.norm(clip.ground[-1, :2] - clip.ground[0, :2])))
        yaw = np.rint(ja_root.looks(clip.final[:, pelvis, :, :3])).astype(int).astype(str).tolist()
        previous = turns[3 + first:3 + first + length]
        if yaw != previous:
            changed = True
            turns[3 + first:3 + first + length] = yaw
        paths[name] = ja_root.side_file([(name, clip.kind, clip.ground, clip.air)]).splitlines()[1:]
        for key in bound:
            entry = chosen[key]
            start, end = ja.piece(entry, clip)
            if cfg[key][:3] != (first + start, end + 1 - start, 0) or not entry.get("physics"):
                raise ValueError("Expected unmodified JA movement " + key)
            record = ja.root_entry(key, entry, clip, start, end)
            if record:
                lines = ja_root.table(record).splitlines()
                start = next(i for i, s in enumerate(lines) if s.startswith("anim "))
                tracks[key] = lines[start:]
    output, fitted = replace_rows(data, model, rows)
    files["_humanoid.gla"] = output
    if changed:
        values = turns[3:]
        files["hips.cfg"] = " ".join(turns[:3]) + "\n" + "\n".join(
            " ".join(values[i:i + 40]) for i in range(0, len(values), 40)) + "\n"
    for filename, tag, mapping in (("rootmotion.cfg", "anim", tracks), ("rootway.txt", "clip", paths)):
        files[filename] = sections(old.read(folder + filename).decode("latin1"), tag, mapping)
    return files, fitted, info


def summarize(steps):
    return " ".join(str(f) + s.rsplit("_", 1)[-1] for f, s in steps)


def gait_cues(low, previous, physics):
    """A landing loop can touch down twice with the same foot."""
    if physics and ja_gait.high_leap(low):
        if not previous:
            raise ValueError("Missing original landing cues")
        for index, sound in previous:
            if (sound not in ("footstep_l", "footstep_r") or not 0 <= index < low.shape[1]
                    or low["lr".index(sound[-1]), index] > ja_floor.HANGS):
                raise ValueError("Airborne or unknown landing cue")
        return previous, "preserve landings"
    steps = ja_gait.contacts(low)
    if steps:
        return [(n, "footstep_" + s) for n, s in steps], "plant"
    raise ValueError(f"No alternating grounded support ({low.min(axis=1)})")


def fit_set(base, source, old, exact, folder, name):
    text = exact.read(folder + "animevents.cfg").decode("latin1")
    cfg = ja.read_animations(exact.read(folder + "animation.cfg").decode("latin1"))
    data = exact.read(folder + "_humanoid.gla")
    model = ghoul2.SkeletonFile.read(data)
    if not np.array_equal(model.base, base.humanoid().file.base):
        raise ValueError("Expected JA joints on " + name)
    chosen = {key: entry for key, entry in ja.MOVES["sets"][name]["moves"].items()
              if entry.get("steps") and entry.get("loop")}
    files, fitted, info = {}, model, {}
    if name == "brute":
        files, fitted, info = brute_loops(base, source, old, folder, data, model, cfg, chosen)
    chosen_keys, preserved, results = {}, {}, []
    grouped = {}
    for key in sorted(chosen):
        a, b, loop, fps = cfg[key]
        if a < len(base.humanoid().file.packed) or a + b > len(fitted.packed) or b < 2 or not fps or loop == -1:
            raise ValueError("Invalid gait " + name + " " + key)
        grouped.setdefault((a, b), []).append(key)
    for (a, b), names in grouped.items():
        low = ja_gait.feet(fitted, fitted.final(slice(a, a+b)))
        before = ja_gait.feet(model, model.final(slice(a, a+b))) if fitted is not model else low
        old_steps = events_in_range(text, cfg, a, b)
        try:
            steps, mode = gait_cues(low, old_steps, all(chosen[k].get("physics") for k in names))
        except ValueError as exc:
            raise ValueError(f"{name} {names}: {exc}") from exc
        for key in names:
            if mode == "plant":
                chosen_keys[key] = steps
            else:
                preserved[key] = steps
        cue_heights = [low["lr".index(s[-1]), n] for n, s in steps]
        results.append(dict(library=name, slots=" ".join(names), first=a, frames=b,
                            mode=mode, cues_old=summarize(old_steps), cues_new=summarize(steps),
                            n_old=len(old_steps), n_new=len(steps), before_floor=round(float(before.min()), 4),
                            after_floor=round(float(low.min()), 4), max_at_cue=round(max(cue_heights), 4)))
    replaced = annotate(text, chosen_keys)
    for key, expected in {**chosen_keys, **preserved}.items():
        if events_in_range(replaced, cfg, *cfg[key][:2]) != expected:
            raise ValueError("Conflicting event placements " + key)
    files["animevents.cfg"] = replaced
    return files, results, info

def export(base, source, pack, exact, target):
    metadata = json.loads(exact.with_suffix(".json").read_text(encoding="utf-8-sig"))
    if (not metadata["exact_ja"] or digest(pack) != metadata["input_sha256"]
            or digest(exact) != metadata["output_sha256"]):
        raise ValueError("The installed pack and JA overlay do not match")
    if target.suffix != ".pk3" or any(target.with_suffix(s).exists() for s in (".json", ".pk3", ".csv")):
        raise FileExistsError("Use a new archive name")
    target.parent.mkdir(exist_ok=True, parents=True)
    records, changed, loops = [], {}, {}
    with zipfile.ZipFile(pack) as old, zipfile.ZipFile(exact) as restored:
        for folder in sorted(metadata["folders"]):
            name = folder.rstrip("/").split("_humanoid_rots_")[-1]
            files, table, assigned = fit_set(base, source, old, restored, folder, name)
            records.extend(table)
            loops.update(assigned)
            for path, data in files.items():
                changed[folder + path] = data.encode("latin1") if isinstance(data, str) else data
            print(name, len(table), "distinct gait ranges", sum(r["n_old"] for r in table),
                  "to", sum(r["n_new"] for r in table), "footstep cues", flush=True)
    if not loops or not records:
        raise ValueError("Missing Brute rig or movement names")
    with zipfile.ZipFile(target, "x") as archive:
        for path, data in sorted(changed.items()):
            archive.writestr(zipfile.ZipInfo(path), data, zipfile.ZIP_DEFLATED, 4)
    with zipfile.ZipFile(target) as archive:
        if set(archive.namelist()) != set(changed) or any(archive.read(k) != v for k, v in changed.items()):
            raise ValueError("Archive verification failed")
    with target.with_suffix(".csv").open("x", encoding="utf-8-sig", newline="") as file:
        writer = csv.DictWriter(file, records[0].keys())
        writer.writeheader()
        writer.writerows(records)
    result = dict(installed=pack.name, previous=exact.name, input_sha256=metadata["input_sha256"],
                  previous_sha256=metadata["output_sha256"], output_sha256=digest(target), clips=loops,
                  affected=sorted(changed), ranges=len(records))
    target.with_suffix(".json").write_text(json.dumps(result, indent=2), encoding="utf-8")
    print(target.name, len(records), "verified spans", result["output_sha256"])
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("extracted", "base", "installed", "exact", "target"):
        parser.add_argument(key, type=Path)
    parser.add_argument("--cache")
    opts = parser.parse_args()
    base = ja.JaBase(str(opts.base))
    source = Game(str(opts.extracted), opts.cache)
    try:
        export(base, source, opts.installed, opts.exact, opts.target)
    finally:
        source.close()
        base.close()
