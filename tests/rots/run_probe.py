"""Cross-check a captured RunF against an original 60 Hz native run.

The controller reports a completed step. The original picture presents the
prior floor position when it first displays that phase (see replay.shown).
Compare displacements relative to the first matched picture in each run.
"""
import argparse
import csv
import json
import math
from pathlib import Path

UNIT = .858


def start(rows, name):
    for i, row in enumerate(rows):
        if row[name] == "RunF":
            return i
    raise ValueError(f"No RunF in {name}")


def distance(a, b, axes):
    return math.hypot(*(float(a[k]) - float(b[k]) for k in axes))


def compare(source, played, scale):
    if not math.isfinite(scale) or scale <= 0:
        raise ValueError("Invalid scale")
    first = start(source, "seq1")
    entry = start(played, "sequence")
    matches = []
    for i in range(first + 4, len(source)):
        src = source[i]
        if src["seq1"] != "RunF":
            break
        if not src["pad1"].startswith("LS") or src["frame"] == source[i-1]["frame"]:
            continue
        j = i - first + entry
        if j >= len(played):
            raise ValueError("Truncated run")
        if (int(src["tick"]) - int(source[first]["tick"]) != i - first
                or int(played[j]["tick"]) - int(played[entry]["tick"]) != j - entry
                or int(played[j]["tick"]) - int(played[j-1]["tick"]) != 1):
            raise ValueError("Missing or repeated simulation tick")
        if not matches:
            source_start, game_start = src, played[j-1]
        baseline = distance(src, source_start, ("x1", "z1")) * UNIT
        here = distance(played[j-1], game_start, ("x", "y"))
        matches.append(dict(source_tick=int(src["tick"]), game_tick=int(played[j]["tick"]),
                            sequence=played[j]["sequence"], phase_error=abs(float(played[j]["frame"]) - float(src["frame1"])),
                            original=baseline, intended=scale * baseline, actual=here,
                            travel_error=abs(here - scale * baseline)))
    if len(matches) < 2:
        raise ValueError("Too few independent RunF pictures")
    speed = 60. / (matches[-1]["source_tick"] - matches[0]["source_tick"])
    return dict(scale=scale, count=len(matches), start=matches[0]["source_tick"], end=matches[-1]["source_tick"],
                **{k + "_speed": matches[-1][k] * speed for k in ("original", "intended", "actual")},
                phase_error=max(r["phase_error"] for r in matches),
                travel_error=max(r["travel_error"] for r in matches),
                changes=sum(r["sequence"] != "RunF" for r in matches)), matches


def table(path):
    with path.open(newline="", encoding="utf-8-sig") as file:
        return list(csv.DictReader(file))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("recordings", type=Path, nargs="+")
    args = parser.parse_args()
    args.output.mkdir(exist_ok=True, parents=True)
    reference = table(args.source)
    result = {}
    for folder in args.recordings:
        log = folder / "run.csv"
        if not log.is_file():
            log = folder / "nicjk/rots_logs/run.csv"
        records = [r for r in table(log) if r["who"] == "0"]
        scales = {int(r["scale"]) or 100 for r in table(folder / "flight-server.csv")
                  if r["id"] == "0" and r["native"] == "1"}
        if len(scales) != 1 or {r["class"] for r in records} != {"Anakin"}:
            raise ValueError(f"Check actor and model scale for {folder.name}")
        summary, rows = compare(reference, records, scales.pop() / 100)
        print(folder.name, summary["count"], "pictures,", round(summary["actual_speed"], 5), "u/s,",
              round(summary["travel_error"], 5), "u max travel error,", summary["changes"], "other actions")
        result[folder.name] = summary
        with (args.output / (folder.name + ".csv")).open("w", newline="", encoding="utf-8-sig") as f:
            w = csv.DictWriter(f, rows[0])
            w.writeheader()
            w.writerows(rows)
    (args.output / "run-summary.json").write_text(json.dumps(result, indent=2), encoding="utf-8")


if __name__ == "__main__":
    main()
