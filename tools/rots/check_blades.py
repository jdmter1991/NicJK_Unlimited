"""Audit held saber paths against locally supplied JA character meshes."""
import argparse
import csv
from pathlib import Path

import numpy as np

from check_motion import read_library
from rots_core import ghoul2, ja, ja_blades, ja_motion


def inspect(skeleton, cfg, model, hilt, mode, selected, divisions=2, lod=0,
            scale=1., length=None, offhand=None):
    if not isinstance(divisions, int) or not 1 <= divisions <= 32:
        raise ValueError("Choose 1 to 32 samples per frame interval")
    if not selected or set(selected) - set(cfg):
        raise ValueError("Select one or more slots from animation.cfg")
    rig = ja_motion.Rig(skeleton)
    body = ja_blades.Body(model, skeleton.names, lod)
    emitters = ja_blades.blades(model, hilt, mode, scale, length, offhand)
    report = []
    for key in dict.fromkeys(selected):
        ids, dt = rig.read(cfg[key])
        count = (len(ids) - 1) * divisions + 1
        samples = np.linspace(ids[0], ids[-1], count)
        hits = []
        for start in range(0, count, 96):
            poses = ghoul2.sampled_pose(skeleton, samples[start:start + 96])
            for i, label, dist, surface, triangle, bone in body.contacts(poses, emitters):
                index = start + i
                hits.append(dict(slot=key, blade=label, samples=count, sample=index,
                                 time_ms=round(index * dt / divisions, 5),
                                 gla_key=round(float(samples[index]), 6), distance=round(dist, 6),
                                 surface=surface, triangle=triangle, bone=bone))
        # Keep a row for each tested blade even if there were no contacts.
        for emitter in emitters:
            if not any(row["blade"] == emitter.name for row in hits):
                hits.append(dict(slot=key, blade=emitter.name, samples=count))
        report.extend(hits)
    return report


def main(args=None):
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("input", type=Path, help="Local animation PK3 or JA skeleton directory")
    cli.add_argument("model", type=Path, help="Matching player GLM")
    cli.add_argument("hilt", type=Path, help="Rigid GLM with *blade1 and, for staff, *blade2")
    cli.add_argument("report", type=Path, help="New CSV")
    cli.add_argument("--mode", required=True, choices=["single", "dual", "staff"])
    cli.add_argument("--only", action="append", required=True, metavar="SLOT",
                     help="Slot played in this mode. Repeat to select more")
    cli.add_argument("--scale", type=float, default=1., help="Uniform player scale factor")
    cli.add_argument("--length", type=float, help="Blade length in world units")
    cli.add_argument("--offhand", type=Path, help="Optional second hilt for dual mode")
    cli.add_argument("--divisions", type=int, default=2, help="Samples per key interval")
    cli.add_argument("--lod", type=int, default=0, help="Zero-based mesh level")
    opts = cli.parse_args(args)
    if opts.report.suffix.lower() != ".csv" or opts.report.exists() or not opts.report.parent.is_dir():
        cli.error("Use a new CSV in an existing folder")
    gla, text = read_library(opts.input)
    second = ghoul2.ModelFile(opts.offhand.read_bytes()) if opts.offhand else None
    rows = inspect(ghoul2.SkeletonFile.read(gla), ja.read_animations(text.decode("latin1")),
                   ghoul2.ModelFile(opts.model.read_bytes()), ghoul2.ModelFile(opts.hilt.read_bytes()),
                   opts.mode, opts.only, opts.divisions, opts.lod, opts.scale, opts.length, second)
    fields = ["slot", "blade", "samples", "sample", "time_ms", "gla_key", "distance", "surface", "triangle", "bone"]
    with opts.report.open("x", encoding="utf-8", newline="") as stream:
        writer = csv.DictWriter(stream, fields)
        writer.writeheader()
        writer.writerows(rows)
    touched = {(r["slot"], r["sample"], r["blade"]) for r in rows if "sample" in r}
    print("Slots", len(set(opts.only)), "blade samples with contact", len(touched))


if __name__ == "__main__":
    main()
