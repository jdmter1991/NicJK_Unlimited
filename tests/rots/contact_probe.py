"""Compare captured native saber geometry to server collision tracks.

A visible blade is a line segment. The original controller can shorten,
lengthen or widen its hit capsule for individual actions. Record both the
sampled authored segment at display phase and the dimensions used by combat.
Do not score an absent, unlit or blended blade as a stationary weapon.
"""
from bisect import bisect_left
from collections import defaultdict
import argparse
import csv
import json
import math
from pathlib import Path


def rows(file):
    if file.exists():
        with file.open(encoding="utf-8-sig", errors="replace", newline="") as src:
            for r in csv.DictReader(src):
                if None not in r and all(v is not None and v.strip() for v in r.values()):
                    yield r


def vec(r, prefix=""):
    return tuple(float(r[prefix + key]) for key in "xyz")


def sub(x, y):
    return tuple(a - b for a, b in zip(x, y))


def add(x, y, scale=1):
    return tuple(a + scale * b for a, b in zip(x, y))


def dot(x, y):
    return sum(a * b for a, b in zip(x, y))


def axis(v):
    length = math.hypot(*v)
    if length <= 1e-6:
        raise ValueError("Degenerate axis")
    return tuple(x / length for x in v)


def turn(point, yaw):
    x, y, z = point
    c, s = math.cos(math.radians(yaw)), math.sin(math.radians(yaw))
    return x * c - y * s, x * s + y * c, z


def segment_stats(a, b, base, tip, radius):
    segment = sub(b, a)
    visible = sub(tip, base)
    alignment = dot(axis(segment), axis(visible))
    direction = axis(segment)
    length = math.hypot(*segment)
    # Axial distance beyond the ends, perpendicular distance to the
    # infinite line, and the part outside the rounded capsule differ.
    def measure(point):
        delta = sub(point, a)
        u = dot(delta, direction)
        axial = max(-u, u - length, 0.0)
        lateral = math.hypot(*add(delta, direction, -u))
        distance = math.hypot(axial, lateral)
        return axial, lateral, distance

    ba, bl, bd = measure(base)
    ta, tl, td = measure(tip)
    error = max(bd, td)
    return dict(angle=math.degrees(math.acos(min(1.0, max(-1.0, alignment)))),
                base=math.dist(base, a), tip=math.dist(tip, b),
                drawn_length=math.dist(base, tip), track_length=math.dist(a, b),
                length_gap=math.dist(a, b) - math.dist(base, tip),
                offset=error, radius=radius, outside=max(error - radius, 0.0),
                lateral=max(bl, tl), base_axial=ba, base_lateral=bl,
                base_outside=max(bd - radius, 0.0), tip_axial=ta, tip_lateral=tl,
                tip_outside=max(td - radius, 0.0))


def percentiles(values):
    s = sorted(x for x in values if math.isfinite(x))
    if not s:
        return None
    return dict(n=len(s), median=round(s[len(s) // 2], 5),
                p95=round(s[math.ceil(.95 * len(s)) - 1], 5), max=round(max(s), 5))


def summarize(samples, keys):
    return {k: percentiles(float(r[k]) for r in samples if r.get(k) is not None)
            for k in keys}


def track(c):
    center = vec(c)
    yaw, scale = float(c["yaw"]), float(c["units"])
    a = add(center, turn(vec(c, "a"), yaw), scale)
    b = add(center, turn(vec(c, "b"), yaw), scale)
    return a, b, float(c["radius"]) * scale


def active_contacts(folder):
    groups = defaultdict(list)
    for v in rows(folder / "volumes.csv"):
        # ROTSV_BLADE = 0. Kicks and thrown objects have independent volumes.
        if int(v["kind"]) == 0:
            groups[(v["id"], v["hand"], v["slot"])].append(v)
    out = {}
    for key, group in groups.items():
        group.sort(key=lambda r: int(r["t"]))
        out[key] = [int(x["t"]) for x in group], group
    return out


def matching(contacts, key, t):
    """Use only the exact instant or a bracket within one active attack.
    A display pose can lie between two samples of the 60 Hz simulation.
    """
    if key not in contacts:
        return None
    times, samples = contacts[key]
    j = bisect_left(times, t)
    if j < len(times) and times[j] == t:
        row = samples[j]
        return vec(row, "a"), vec(row, "b"), float(row["radius"]), "exact"
    if not j or j >= len(times) or not 0 < times[j] - times[j - 1] <= 17:
        return None
    x, y = samples[j - 1], samples[j]
    if x["attack"] != y["attack"] or y["fresh"] != "0":
        return None
    w = (t - times[j - 1]) / (times[j] - times[j - 1])
    def at(prefix):
        a, b = vec(x, prefix), vec(y, prefix)
        return add(a, sub(b, a), w)
    # BG_RotsSweep uses the new radius throughout its chord. This
    # estimate gives the chord at render time, not its discrete tests.
    return at("a"), at("b"), float(y["radius"]), "bracket"

def index(folder):
    """Match the local rendered character only. Remote interpolation uses
    another clock and must not be joined to the local player command.
    """
    shown = {(r['time'], r['t'], r['id']): r for r in rows(folder / "display.csv")
             if int(r["own"])}
    clock = {(r["t"], r["id"]): r for r in rows(folder / "clock.csv")}
    server = {(r["t"], r["id"], r["hand"]): r for r in rows(folder / "capsule.csv")
              if int(r["hand"]) >= 0}
    tracked = {(r["id"], r["slot"], r["hand"]) for r in server.values()}
    contacts = active_contacts(folder)
    seen = set()
    for blade in rows(folder / "light.csv"):
        key = blade['time'], blade['t'], blade['id']
        unique = key + (blade['hand'],)
        if unique in seen:
            continue
        seen.add(unique)
        display = shown.get(key)
        c = server.get(unique[1:])
        if not display or float(blade['length']) <= 0.1:
            continue
        if not c:
            tick = clock.get((blade["t"], blade["id"]))
            if not tick:
                yield "unpaired_time", None
            elif (blade["id"], tick["slot"], blade["hand"]) not in tracked:
                yield "no_captured_track", None
            else:
                yield "missing", None
            continue
        if c["slot"] != display["slot"] or abs(float(display["phase"]) - float(c["phase"])) > .005:
            yield 'different_phase', None
            continue
        # A partial blade ignition or a wall-shortened tip is still measured.
        base, d = vec(blade, "base_"), vec(blade)
        if math.hypot(*d) <= .0001:
            yield "degenerate", None
            continue
        tip = add(base, axis(d), float(blade["length"]))
        a, b, radius = track(c)
        if math.dist(a, b) <= .0001:
            yield "degenerate", None
            continue
        # The renderer offsets each resized model about its feet. The
        # collision trace stores floor-space Z. Preserve the actual offset
        # in raw metrics and remove only translation in the centered pass.
        scale = float(display["scale"]) or 1.0
        origin = vec(c)[:2] + (float(c["z"]) + 24.0 * scale,)
        shift = sub(origin, vec(blade, "p"))
        adj_base, adj_tip = add(base, shift), add(tip, shift)
        values = segment_stats(a, b, base, tip, radius)
        centered = segment_stats(a, b, adj_base, adj_tip, radius)
        live = int(c["live"])
        blend = float(c["blend"]) > 0 or float(display["blend"]) > 0
        data = dict(t=int(c["t"]), draw=int(blade["time"]), hand=int(blade["hand"]),
                    clip=display["clip"], slot=int(c["slot"]), phase=float(c["phase"]),
                    active=live, blend=int(blend), scale=float(c["units"]),
                    shift=math.hypot(*shift), grow=float(c["grow"]), width=float(c["width"]),
                    origin_yaw=abs((float(blade["lerp"]) - float(c["yaw"]) + 180) % 360 - 180),
                    dir_norm=math.hypot(*d), **values, centered_base=centered["base"],
                    centered_tip=centered["tip"], centered_lateral=centered["lateral"])
        data["collision"] = ""
        data["row_id"] = int(c["id"])
        for key in values:
            data["actual_" + key] = None
        match = matching(contacts, (c["id"], c["hand"], c["slot"]), int(c["t"]))
        if match:
            a, b, radius, method = match
            if math.dist(a, b) > .0001:
                data["collision"] = method
                collision = segment_stats(a, b, base, tip, radius)
                for key in collision:
                    if "actual_" + key in data:
                        data["actual_" + key] = collision[key]
        yield "blend" if blend else "active" if live else "held", data


def analyze(folder):
    counts, records = defaultdict(int), []
    for group, values in index(folder):
        counts[group] += 1
        if values:
            records.append(dict(group=group, **values))
    if not records:
        raise ValueError(f"{folder.name} has no matched blade captures, counts {dict(counts)}")
    measures = ("angle base tip drawn_length track_length length_gap lateral offset radius outside "
                "origin_yaw dir_norm shift centered_base centered_tip centered_lateral actual_angle "
                "actual_base actual_tip actual_lateral actual_offset actual_outside actual_radius "
                "actual_track_length").split()
    measures += [prefix + end + "_" + metric for prefix in ("", "actual_")
                 for end in ("base", "tip") for metric in ("axial", "lateral", "outside")]
    def grouped(by):
        groups = defaultdict(list)
        for row in records:
            groups[by(row)].append(row)
        return {key: summarize(rr, measures) for key, rr in sorted(groups.items())}
    result = dict(counts=dict(counts), group=grouped(lambda r: r["group"]),
                  clip=grouped(lambda r: r["clip"] + " / " + r["group"]),
                  hand=grouped(lambda r: str(r["hand"]) + " / " + r["group"]),
                  contact=grouped(lambda r: r["collision"] or "unmatched"))
    with (folder / "blades-joined.csv").open("w", newline="", encoding="utf-8-sig") as file:
        w = csv.DictWriter(file, records[0])
        w.writeheader()
        for row in records:
            w.writerow({k: round(v, 6) if isinstance(v, float) else v for k, v in row.items()})
    (folder / "blades-joined.json").write_text(json.dumps(result, indent=2), encoding="utf-8")
    print(folder.name, dict(counts), flush=True)
    for group, samples in result["group"].items():
        print(group, [(k, samples[k]["median"], samples[k]["p95"])
                     for k in ("angle", "centered_lateral", "actual_lateral", "actual_outside")
                     if samples[k]], flush=True)
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folders", type=Path, nargs="+")
    for folder in parser.parse_args().folders:
        analyze(folder)
