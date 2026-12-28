"""Join private Ghoul2 bolt and ray captures by command and source pose.

The server applies all three casts to one skeleton in a single frame. A unit
cast is made at fixed offsets above the collision floor. The two other casts
move those offsets by the fighter's scale and keep the floor fixed. The old
server and the candidate then see exactly the same world ray. Distances are
reported in unscaled model units relative to the physics origin.
"""
import argparse
import csv
import json
import math
from collections import defaultdict
from pathlib import Path


def load(path):
    with path.open(newline="", encoding="utf-8-sig") as src:
        for record in csv.DictReader(src):
            if None in record or None in record.values():
                raise ValueError(f"{path}: incomplete sample")
            yield record


def stats(values):
    if not values:
        return {"count": 0}
    ordered = sorted(values)
    if not all(map(math.isfinite, ordered)):
        raise ValueError("Non-finite measurement")
    return dict(count=len(ordered), median=ordered[(len(ordered) - 1) // 2],
                p95=ordered[math.ceil(.95 * len(ordered)) - 1], maximum=ordered[-1])


def rays(rows):
    groups = defaultdict(dict)
    for r in rows:
        key = tuple(r[k] for k in ("time", "t", "y", "h", "size"))
        kind = int(r["kind"])
        if kind in groups[key]:
            raise ValueError(f"Duplicate cast {key} {kind}")
        groups[key][kind] = r
    results = {}
    if not groups or any(set(g) != {0, 1, 2} for g in groups.values()):
        raise ValueError("Missing simultaneous unit, previous or candidate casts")
    for kind, label in ((1, "previous"), (2, "candidate")):
        ref_hits = both = extra = missed = changed = 0
        differences = []
        for g in groups.values():
            ref, other = g[0], g[kind]
            hit, hit2 = int(ref["hit"]), int(other["hit"])
            if hit not in (0, 1) or hit2 not in (0, 1):
                raise ValueError("Invalid ray state")
            ref_hits += hit
            if hit and hit2:
                both += 1
                changed += ref["index"] != other["index"]
                differences.append(abs(float(ref["x"]) - float(other["x"])))
            elif hit:
                missed += 1
            elif hit2:
                extra += 1
        results[label] = dict(casts=len(groups), baseline_hits=ref_hits, both=both,
                              missed=missed, extra=extra, changed_surface=changed,
                              axial_error=stats(differences))
    return results

def bolts(server, client):
    def keyed(rows, kinds):
        result = {}
        for r in rows:
            kind = int(r["kind"])
            if kind not in kinds:
                raise ValueError(f"Unknown transform {kind}")
            if float(r["blend"]) > 0:
                continue
            key = (int(r["t"]), r["clip"], float(r["gla"]), r["name"])
            sample = tuple(float(r[k]) for k in ("x", "y", "h", "sz", "z"))
            if not all(map(math.isfinite, sample + (key[2],))):
                raise ValueError("Invalid bolt measurement")
            result.setdefault((key, kind), sample)
        return result

    host, drawn = keyed(server, {1, 2}), keyed(client, {3})
    delta = defaultdict(list)
    lift = []
    sizes = set()
    for (key, _), measured in drawn.items():
        if (key, 1) not in host or (key, 2) not in host:
            continue
        corrected = host[key, 2]
        size = measured[3] or 1.0
        if abs(corrected[3] - size) > .00001:
            raise ValueError(f"Model scales differ at {key}")
        sizes.add(size)
        lift.append(abs(measured[4] - corrected[4]))
        for source, label in ((host[key, 1], "previous"), (corrected, "candidate")):
            distance = math.dist(measured[:3], source[:3])
            delta[key[-1], label].append(distance)
            delta["all", label].append(distance)
    return dict(sizes=sorted(sizes), display_samples=len(drawn), lift_error=stats(lift),
                errors={name: {label: stats(delta[name, label]) for label in ("previous", "candidate")}
                        for name in sorted({k[0] for k in delta})})


def transition_bolts(server, client):
    """Compare the final observed collision and display tags at each input pose.

    Repeated calls in one command can include an early, pre-draw observation.
    Match the last of each kind. Include a pose if either side is blending,
    even if the other has already stopped. Never match different source frames.
    """
    def latest(rows, kind):
        result = {}
        for r in rows:
            if int(r["kind"]) != kind:
                continue
            key = (int(r["t"]), r["clip"], float(r["gla"]), r["name"])
            point = tuple(float(r[k]) for k in ("x", "y", "h"))
            remaining = float(r["blend"])
            size = float(r["sz"]) or 1.0
            if not all(map(math.isfinite, point + (key[2], remaining, size))):
                raise ValueError(f"Invalid transition measurement at {key}")
            result[key] = point, remaining > 0, size
        return result

    host = latest(server, 2)
    drawn = latest(client, 3)
    distances = defaultdict(list)
    one_sided = 0
    for key in host.keys() & drawn.keys():
        a, start, size = host[key]
        b, shown, rendered_size = drawn[key]
        if not (start or shown):
            continue
        if abs(size - rendered_size) > .00001:
            raise ValueError(f"Model scales differ during transition at {key}")
        one_sided += start != shown
        error = math.dist(a, b)
        distances[key[-1]].append(error)
        distances["all"].append(error)
    return dict(host_only=len(host.keys() - drawn.keys()), display_only=len(drawn.keys() - host.keys()),
                one_sided=one_sided, errors={k: stats(distances[k]) for k in sorted(distances)})


def analyse(folder):
    server = list(load(folder / "server-bolts.csv"))
    client = list(load(folder / "client-bolts.csv"))
    result = bolts(server, client)
    result["transitions"] = transition_bolts(server, client)
    result["rays"] = rays(load(folder / "rays.csv"))
    if not result["lift_error"]["count"] or not result["rays"]["candidate"]["both"]:
        raise ValueError(f"{folder.name}: no aligned poses or positive cast controls")
    return result


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("folders", type=Path, nargs="+")
    cli.add_argument("--output", type=Path)
    args = cli.parse_args()
    if len(set(f.name for f in args.folders)) != len(args.folders):
        cli.error("Capture folder names must be distinct")
    results = {f.name: analyse(f) for f in args.folders}
    report = json.dumps(results, indent=2) + "\n"
    if args.output:
        args.output.write_text(report, encoding="utf-8")
    print(report, end="")
