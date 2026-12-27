"""Report skin stretching and compression in a JA humanoid. Local files only."""
import argparse
import csv
from pathlib import Path

from check_motion import ranges, read_library
from rots_core import ghoul2, ja, ja_motion, ja_skin


def inspect(skeleton, cfg, model, selected=(), lod=0):
    rig = ja_motion.Rig(skeleton)
    if selected:
        absent = set(selected).difference(cfg)
        if absent:
            raise ValueError("Missing slots: " + ", ".join(sorted(absent)))
        slots = {key: rig.read(cfg[key]) for key in selected}
    else:
        _, slots = ranges(rig, cfg)
    groups = ja_skin.regions(model, skeleton.names, lod)
    if not groups:
        raise ValueError("No visible weighted joint edges. Check the model, skeleton and level of detail.")
    rows = []
    for key, (idx, dt) in slots.items():
        posed = skeleton.final(idx)
        for group, region in groups.items():
            values = region.measure(posed, dt)
            for label in ("low", "high", "change"):
                offset = values.pop(label + "_frame")
                values[label + "_key"] = int(idx[offset]) if offset != "" else ""
            row = dict(slot=key, region=group, frame_count=len(idx), interval_ms=dt)
            row.update({name: round(v, 6) if isinstance(v, float) else v for name, v in values.items()})
            rows.append(row)
    return rows


def main(args=None):
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("input", type=Path, help="Local PK3 or JA skeleton directory")
    cli.add_argument("model", type=Path, help="Matching player model.glm")
    cli.add_argument("report", type=Path, help="New CSV")
    cli.add_argument("--only", action="append", default=[], metavar="SLOT",
                     help="Measure the named slot, including stock references. Repeat to select more")
    cli.add_argument("--lod", type=int, default=0, help="Zero-based mesh level")
    opts = cli.parse_args(args)
    if opts.report.suffix.lower() != ".csv" or opts.report.exists() or not opts.report.parent.is_dir():
        cli.error("Use a new CSV in an existing folder")
    gla, text = read_library(opts.input)
    rows = inspect(ghoul2.SkeletonFile.read(gla), ja.read_animations(text.decode("latin1")),
                   ghoul2.ModelFile(opts.model.read_bytes()), opts.only, opts.lod)
    with opts.report.open("x", encoding="utf-8", newline="") as stream:
        writer = csv.DictWriter(stream, list(rows[0]))
        writer.writeheader()
        writer.writerows(rows)
    print("Slots", len({r["slot"] for r in rows}), "regions", ", ".join(sorted({r["region"] for r in rows})))


if __name__ == "__main__":
    main()
