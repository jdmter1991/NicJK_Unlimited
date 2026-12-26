"""Audit 60 Hz native fighter logs against the installed rots.dat root table.

Give one or more rots_logs directories (or game homes containing those
directories). No reference game installation is needed for this comparison.
Use --scale 1.18 with an explicit scale override if the private server
instrumentation did not record the model size. Regular logs use class scale.

Reported errors measure planar travel per step, independently of heading.
We also check headings for straight stretches. Blends, clip wraps, airborne
and held states have additional motion rules and are counted separately.
A disagreement is evidence to inspect in context, not a velocity override.
"""
import argparse
from collections import Counter
import csv
import hashlib
import itertools
import json
import math
from pathlib import Path
import statistics
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools" / "rots"))
from rots_core.fights import Moves
from rots_core.coords import SCALE


def point(keys, frame):
    at = min(len(keys) - 1, max(0., frame))
    i = int(at)
    a, b = keys[i], keys[min(i + 1, len(keys) - 1)]
    return tuple(x + (at - i) * (y - x) for x, y in zip(a, b))


def delta(a, b):
    return b[0] - a[0], b[1] - a[1]


def add_turn(vec, angle):
    angle = math.radians(angle)
    c, s = math.cos(angle), math.sin(angle)
    return c*vec[0] - s*vec[1], s*vec[0] + c*vec[1]


def distance(vec):
    return math.hypot(*vec)


def read(path):
    with path.open(encoding="utf-8-sig", newline="") as fp:
        return [r for r in csv.DictReader(fp) if None not in r and None not in r.values()]


def read_scale(home, who):
    path = home / "flight-server.csv"
    if not path.is_file():
        return None
    with path.open(encoding="utf-8-sig", newline="") as fp:
        counts = Counter(float(r["scale"]) for r in csv.DictReader(fp)
                         if r.get("id") == who and r.get("native") == "1" and r.get("scale"))
    if not counts:
        return None
    value = counts.most_common(1)[0][0]
    return value / 100 if value > 0 else None


class RootLog:
    def __init__(self, path):
        data = Moves(str(path))
        self.curves = {}
        self.scales = {r["name"].casefold(): r["scale"] for r in data.profiles()}
        root = data._lumps["ROOT"]
        for entry in data._lumps["CLIPS"]:
            offset, length = entry[4], entry[1]
            name = data._text(entry[0]).casefold()
            if offset == 0xffffffff:
                self.curves[name] = None
                continue
            if not length or offset + length > len(root):
                raise ValueError(f"{name} outside the movement table")
            self.curves[name] = root[offset:offset+length]

    def sequence(self, group, scale, counts):
        key = group[0]["animation"].casefold()
        for a, b in zip(group, group[1:]):
            if key not in self.curves:
                counts["unbound"] += 1
                continue
            curve = self.curves[key]
            if not curve:
                counts["no_root"] += 1
                continue
            if int(b["tick"]) - int(a["tick"]) != 1:
                counts["gap"] += 1
                continue
            if any(int(r["partner"]) >= 0 or int(r["held_by"]) >= 0 for r in (a, b)):
                counts["paired"] += 1
                continue
            if int(a["airborne"]) or int(b["airborne"]):
                counts["air"] += 1
                continue
            if int(a["blend_left"]) or int(b["blend_left"]):
                counts["blend"] += 1
                continue
            first, last = float(a["frame"]), float(b["frame"])
            if min(first, last) < 0 or max(first, last) > len(curve)-1 or abs(last-first) > 3:
                counts["wrap_or_seek"] += 1
                continue
            if first == last:
                counts["held"] += 1
                continue
            r0, r1 = point(curve, first), point(curve, last)
            raw = delta(r0, r1)
            size = SCALE * scale
            projected = tuple(u*size for u in raw)
            actual = tuple(float(b[k])-float(a[k]) for k in ("x", "y"))
            units = distance(projected)
            observed = distance(actual)
            yaw = float(b["yaw"]) - r1[2]
            oriented = add_turn(projected, yaw)
            position = math.dist(oriented, actual)
            counts["measured"] += 1
            yield dict(tick=int(b["tick"]), frame=last, advance=abs(last-first),
                       root=units, actual=observed, error=abs(observed-units),
                       planar_error=position, blade=b["blades"], yaw=float(b["yaw"]),
                       double_error=abs(observed-2*units), no_error=observed)

    def series(self, path, scale, who):
        path = path.resolve()
        if path.is_file():
            files = [path]
            directory = path.parent
        else:
            directory = next((p for p in (path / "nicjk" / "rots_logs", path / "rots_logs", path)
                              if p.is_dir()), path)
            files = sorted(p for p in directory.glob("*.csv") if not p.stem.endswith("_events"))
        home = directory.parent.parent if directory.name == "rots_logs" else directory
        chosen = scale or read_scale(home, who)
        for file in files:
            records = [r for r in read(file) if r.get("who") == who]
            if not records:
                continue
            labels = ("class", "sequence", "animation", "starts")
            for identity, rows in itertools.groupby(records, lambda r: tuple(r[k] for k in labels)):
                actor, sequence, clip, starts = identity
                factor = chosen or self.scales[actor.casefold()]
                group = list(rows)
                counts = Counter()
                steps = list(self.sequence(group, factor, counts))
                if sum(counts.values()) != len(group)-1:
                    raise ValueError("An input interval disappeared")
                row = dict(run=home.name, test=file.stem, who=who, actor=actor, scale=factor,
                           sequence=sequence, clip=clip, instance=starts,
                           first=int(group[0]["tick"]), last=int(group[-1]["tick"]),
                           samples=len(group), measured=len(steps), rules=json.dumps(dict(counts), sort_keys=True))
                row.update(metrics(steps))
                yield row, steps

def metrics(steps):
    def collect(key):
        return [r[key] for r in steps]
    def total(key):
        return round(sum(collect(key)), 5)
    def mean(key, gain=1):
        return round(gain*statistics.fmean(collect(key)), 5) if steps else None
    def worst(key):
        return round(max(collect(key)), 5) if steps else None
    raw = total("root")
    actual = total("actual")
    return dict(duration_ms=round(len(steps)*1000/60, 4), phase_per_tick=mean("advance"),
                root=raw, measured_travel=actual, ratio=round(actual/raw, 6) if raw else None,
                speed_reference=mean("root", 60), speed_measured=mean("actual", 60),
                per_tick_error=mean("error"), max_error=worst("error"),
                heading_included=mean("planar_error"), max_planar_error=worst("planar_error"),
                zero_motion_error=mean("no_error"), doubled_motion_error=mean("double_error"))


def save(path, records):
    if not records:
        raise ValueError(f"No records for {path.name}")
    with path.open("w", encoding="utf-8-sig", newline="") as fp:
        table = csv.DictWriter(fp, list(records[0]))
        table.writeheader()
        table.writerows(records)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("data", type=Path)
    parser.add_argument("dest", type=Path)
    parser.add_argument("runs", type=Path, nargs="+")
    parser.add_argument("--scale", type=float)
    parser.add_argument("--who", default="0")
    parser.add_argument("--steps", action="store_true")
    args = parser.parse_args()
    if args.scale is not None and not 0 < args.scale <= 10:
        parser.error("Choose a positive model scale factor")
    audit = RootLog(args.data)
    results, steps = [], []
    for path in args.runs:
        n = len(results)
        for group, part in audit.series(path, args.scale, args.who):
            results.append(group)
            if args.steps:
                for r in part:
                    steps.append(dict(run=group["run"], test=group["test"], sequence=group["sequence"],
                                      actor=group["actor"], clip=group["clip"], **r))
        if n == len(results):
            raise ValueError(f"No fighter {args.who} in {path}")
    count = sum(r["measured"] for r in results)
    if not count:
        raise ValueError("No matching root intervals")
    args.dest.mkdir(exist_ok=True, parents=True)
    save(args.dest / "root.csv", results)
    if args.steps:
        save(args.dest / "steps.csv", steps)
    summary = dict(data_sha256=hashlib.sha256(args.data.read_bytes()).hexdigest(),
                   who=args.who, runs=[p.name for p in args.runs], groups=len(results), intervals=count)
    (args.dest / "coverage.json").write_text(json.dumps(summary, indent=2), encoding="utf-8")
    print(summary)


if __name__ == "__main__":
    main()
