"""Audit one locally produced JA humanoid. Optionally clean explicitly named clips.

Run python check_motion.py --help from tools/rots. Only use your own input
files. No installation, asset selection or network access is performed.
"""
import argparse
import csv
import hashlib
import io
from pathlib import Path
import zipfile

import numpy as np

from rots_core import ghoul2, ja, ja_motion


def read_library(path):
    if path.is_dir():
        return (path / "_humanoid.gla").read_bytes(), (path / "animation.cfg").read_bytes()
    with zipfile.ZipFile(path) as archive:
        choices = [item for item in archive.namelist() if item.lower().endswith("/_humanoid.gla")]
        if len(choices) != 1:
            raise ValueError("Expected one JA humanoid per pack")
        key = choices[0]
        cfg = key.rsplit("/", 1)[0] + "/animation.cfg"
        if archive.namelist().count(cfg) != 1:
            raise ValueError("Expected a single animation.cfg beside the GLA")
        return archive.read(key), archive.read(cfg)


def ranges(rig, cfg):
    """The renderer flag supplies the end of the protected prefix."""
    sk = rig.sk
    starts = set(flag >> 16 for flag in sk.flags if flag & ghoul2.TURN_FROM)
    if len(starts) != 1 or any(not flag & ghoul2.TURN_FROM for flag in sk.flags):
        raise ValueError("Expected JA suffix interpolation on every bone")
    start = starts.pop()
    if not 0 < start < len(sk.packed):
        raise ValueError("Missing or invalid suffix boundary")
    occupied = np.zeros(len(sk.packed), bool)
    slots = {}
    for key, spec in cfg.items():
        first, count = spec[:2]
        if first < start:
            if first + count > start:
                raise ValueError("Slot overlaps the protected prefix: " + key)
            continue
        idx, dt = rig.read(spec)
        if np.any(occupied[idx]):
            raise ValueError("Shared animation range: " + key)
        occupied[idx] = True
        slots[key] = (idx, dt)
    if not slots:
        raise ValueError("No replacement slots in this library")
    return start, slots


def measurements(rig, key, clips, idx, dt, stage):
    for bone, values in rig.measure(clips, dt).items():
        yield dict(slot=key, stage=stage, bone=bone, interval_ms=dt,
                   first=int(idx[0]), count=len(idx), peak_key=int(idx[values["at"]]),
                   step=round(values["step"], 4), change=round(values["change"], 4),
                   flex=round(values["flex"], 4) if "flex" in values else "",
                   twist=round(values["twist"], 4) if "twist" in values else "",
                   **{k: round(values[k], 4) if k in values else "" for k in
                      ("bend", "bend_ms", "length_error", "tag_step", "tag_shift")})


def inspect(sk, cfg, arms=(), jumps=(), only=()):
    rig = ja_motion.Rig(sk)
    start, slots = ranges(rig, cfg)
    edit = set(arms) | set(jumps)
    consider = (set(only) if only else set(slots)) | edit
    bad = consider.difference(slots)
    if bad:
        raise ValueError("Unknown or protected slots: " + ", ".join(sorted(bad)))
    rows = []
    packed = sk.packed.copy() if edit else None
    for key, (idx, dt) in slots.items():
        if key not in consider:
            continue
        clip = sk.packed[idx]
        rows.extend(measurements(rig, key, clip, idx, dt, "source"))
        if key in edit:
            fixed = rig.improve(clip, dt, arms=key in arms, airborne=key in jumps)
            if not np.array_equal(fixed[[0, -1]], clip[[0, -1]]):
                raise ValueError("Changed a chain endpoint: " + key)
            rows.extend(measurements(rig, key, fixed, idx, dt, "candidate"))
            packed[idx] = fixed
    if not edit:
        return rows, None
    if not np.array_equal(sk.packed[:start], packed[:start]):
        raise ValueError("Changed protected JA frames")
    result = ghoul2.SkeletonFile(sk.name, sk.names, sk.parents, sk.base, packed, sk.scale, sk.flags)
    data = result.write()
    readback = ghoul2.SkeletonFile.read(data)
    if (readback.names != sk.names or readback.flags != sk.flags or readback.parents != sk.parents or
            not np.array_equal(sk.base, readback.base) or not np.array_equal(packed, readback.packed)):
        raise ValueError("The round trip changed the skeleton")
    return rows, data


def main(args=None):
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("input", type=Path, help="Local PK3 or directory with _humanoid.gla and animation.cfg")
    cli.add_argument("report", type=Path, help="New CSV for measured joints")
    cli.add_argument("--only", action="append", default=[], metavar="SLOT", help="Limit the audit to these slots")
    cli.add_argument("--arms", action="append", default=[], metavar="SLOT", help="Reduce arm roll while holding the palms")
    cli.add_argument("--air", action="append", default=[], metavar="SLOT", help="Fit knees and ankles on an airborne clip")
    cli.add_argument("--candidate", type=Path, help="Write a new GLA for comparison, never overwrite a file")
    opts = cli.parse_args(args)
    if bool(opts.arms or opts.air) != bool(opts.candidate):
        cli.error("--arms or --air requires --candidate and vice versa")
    if opts.report.suffix.lower() != ".csv" or (opts.candidate and opts.candidate.suffix.lower() != ".gla"):
        cli.error("Use .csv for the report and .gla for the candidate")
    for f in (opts.report, opts.candidate):
        if f and (f.exists() or not f.parent.is_dir()):
            cli.error("Expected a new file in an existing directory: " + str(f))
    gla, text = read_library(opts.input)
    cfg = ja.read_animations(text.decode("latin1"))
    rows, data = inspect(ghoul2.SkeletonFile.read(gla), cfg, opts.arms, opts.air, opts.only)
    buffer = io.StringIO(newline="")
    writer = csv.DictWriter(buffer, list(rows[0]))
    writer.writeheader()
    writer.writerows(rows)
    with opts.report.open("x", encoding="utf-8", newline="") as stream:
        stream.write(buffer.getvalue())
    if data is not None:
        with opts.candidate.open("xb") as stream:
            stream.write(data)
        print("Candidate SHA-256", hashlib.sha256(data).hexdigest())
    print("Source SHA-256", hashlib.sha256(gla).hexdigest())
    print("Slots", len(set(r["slot"] for r in rows)), "joint measurements", len(rows))


if __name__ == "__main__":
    main()
