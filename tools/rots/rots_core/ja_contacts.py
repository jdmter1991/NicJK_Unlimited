"""Match dedicated JA trace captures to the exact packed swings in a review.

Input tables are produced by tests/rots/style_probe.py. Only single strokes
with a known 40-unit full blade, a matching stock control, matching pose bytes
and the same weapon timer are eligible. No private log lines enter the page.
"""
import argparse
import csv
from collections import defaultdict
import hashlib
import json
import math
from pathlib import Path
import re
import zipfile

from . import ghoul2, ja, ja_emitter, ja_library
from .audit_md import frames


def table(path):
    with path.open(newline="", encoding="utf-8-sig") as file:
        yield from csv.DictReader(file)


def digest(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def binding(run, stock):
    """Use the Kyle-specific fixture. Do not silently use a stale manifest."""
    root = run / "nicjk"
    text = (root / "per-model-anims-config.cfg").read_text(encoding="utf-8-sig")
    rules = [line.split("//")[0].strip() for line in text.splitlines()]
    rules = [s for s in rules if s]
    if not rules:
        return None, None, stock
    if rules != ["skeleton kyle " + ja_library.LIBRARY + "_humanoid"]:
        raise ValueError(f"{run.name}: unexpected model binding")
    files = list(root.glob("*ja_select*.pk3"))
    if len(files) != 1:
        raise ValueError(f"{run.name}: need one isolated development pack")
    with zipfile.ZipFile(files[0]) as z:
        cfg = ja.read_animations(z.read(ja_library.LIBRARY + "animation.cfg").decode("latin1"))
        model = ghoul2.SkeletonFile.read(z.read(ja_library.LIBRARY + "_humanoid.gla"))
    return model, cfg, digest(files[0])


def match(slot, pack):
    model, cfg, _ = pack
    if model is None:
        return "ja"
    key = slot["id"]
    stored = cfg.get(key)
    if not stored or tuple(stored[1:]) != tuple(slot["stock"][1:]):
        return None
    ids = frames(stored)
    if len(ids) < 2 or min(ids) < 0 or max(ids) >= len(model.packed):
        raise ValueError("Invalid review span")
    sha = ja_library.sha(model.packed[ids].astype("<u2").tobytes())
    for item in slot["candidates"]:
        if sha == item["packedSha256"]:
            return sha
    return None


def samples(poses, duration):
    points = []
    for r in poses:
        if r["complete"] != "True":
            continue
        def xyz(name):
            forward, left, up = (float(r[name + "_" + s]) - float(r["origin_" + s]) for s in "xyz")
            return [round(left, 4), round(-forward, 4), round(up + 24., 4)]
        hilt, tip = xyz("base"), xyz("tip")
        time = int(r["cut_ms"])
        length = math.dist(hilt, tip)
        if not math.isfinite(length) or abs(length - 40.) > .05:
            raise ValueError("Expected complete 40-unit blade")
        if time < 0 or time > duration or (points and time <= points[-1][0]):
            raise ValueError("Sample outside the active animation or out of order")
        points.append([time, hilt, tip])
    return points


def case_key(row):
    return int(row["trial"]), row["slot"], int(row["dx"]), int(row["dy"]), int(row["target_weapon"])


def outcomes(times, route, hits, ready):
    """Use the next real command boundary, including the first ready tick.

    The published full receipt still includes late idle touches. The table
    separates these so a point of idle damage cannot turn a missed cut into a hit.
    """
    if (len(times) != len(route) or not times or times[0] != 0
            or any(t >= u for t, u in zip(times, times[1:]))
            or (ready is not None and ready <= times[-1])):
        raise ValueError("Invalid move clock")
    if (any(len(hit) != 3 or hit[0] < 0 or hit[1] <= 0 for hit in hits)
            or any(a[0] > b[0] for a, b in zip(hits, hits[1:]))):
        raise ValueError("Invalid damage order or value")
    if ready is None:
        return dict(beforeReady=None, afterReady=None, firstMove=None)
    during = [hit for hit in hits if hit[0] < ready]
    first = None
    if during:
        first = route[sum(t <= during[0][0] for t in times) - 1]
    return dict(beforeReady=sum(hit[1] for hit in during),
                afterReady=sum(hit[1] for hit in hits if hit[0] >= ready), firstMove=first)


def capture(row, poses, limit):
    if (row["native"] != "False" or row["has_jump"] != "False" or row["received_second"] != "False"
            or row["kind"] == "follow" or row["follow"]):
        return None
    times, timers = json.loads(row["ms"]), json.loads(row["timers"])
    motions = json.loads(row["actual"])
    if (len(times) < 2 or len(timers) < 2 or int(timers[1]) != limit
            or len(motions) < 2 or motions[1] != row["slot"]):
        return None
    if any(int(r["ms"]) - int(r["cut_ms"]) != int(times[1]) for r in poses):
        raise ValueError("Blade time does not match the attack")
    points = samples(poses, limit)
    if len(points) != int(row["complete_blades"]):
        raise ValueError("Incomplete blade report")
    if len(points) < 2:
        return None
    hits = json.loads(row["hits"])
    first = row["first_hit_ms"]
    if ((int(first) if first else None) != (hits[0][0] if hits else None)
            or sum(h[1] for h in hits) != int(row["damage"])):
        raise ValueError("Damage receipt does not match the report")
    ready = int(row["ready_ms"]) if row["ready_ms"] else None
    route = json.loads(row["route"])
    return dict(points=points, damage=int(row["damage"]),
                first=int(first) if first else None, fired=int(times[1]),
                route=route, hits=hits, recovery=ready, **outcomes(times, route, hits, ready))


def group_capture(encounters, case):
    """Overlay studies only if control name, setup and full control agree."""
    for known in encounters:
        if any(known[k] != case[k] for k in ("trial", "forward", "left", "target", "guard", "control")):
            continue
        tests = case["paths"]
        base = known["paths"]
        if base["ja"] != tests["ja"]:
            raise ValueError("Control differs across repeats of the same encounter")
        if any(base[k] != tests[k] for k in base.keys() & tests.keys()):
            raise ValueError("Repeated study differs for matching poses in the same encounter")
        base.update(tests)
        return
    encounters.append(case)


def compare(catalog, base, runs, comparisons):
    files = ja_emitter.Single(base, base.humanoid()).info
    if catalog.get("saber") != files:
        raise ValueError("This capture requires the matched single_1 review")
    for name in ("_humanoid.gla", "animation.cfg"):
        if catalog["inputs"][name] != ja_library.sha(base.read(ja.HUMANOID + name)):
            raise ValueError("Unmatched JA source")
    stock = catalog["inputs"]["_humanoid.gla"]
    index = {s["id"]: s for s in catalog["slots"]}
    traces = defaultdict(list)
    audit = []
    for folder, control, study in comparisons:
        if not all(re.fullmatch(r"[A-Za-z0-9_-]+", n) for n in (control, study)):
            raise ValueError("Use simple run names")
        types = {k: binding(runs / k, stock) for k in (control, study)}
        if types[control][0] is not None or types[study][0] is None:
            raise ValueError("Expected one stock and one development test")
        model = types[study][0]
        original = base.humanoid().file
        flags = ja_library.arm_flags(original, 1)
        if (len(model.flags) != len(flags) or original.names != model.names
                or original.parents != model.parents or original.scale != model.scale
                or len(model.packed) <= len(original.packed)):
            raise ValueError("Incompatible skeleton")
        routes = {k: {} for k in (control, study)}
        blades = defaultdict(list)
        for r in table(folder / "blade-poses.csv"):
            blades[r["test"], int(r["trial"]), r["slot"]].append(r)
        seen = set()
        for r in table(folder / "styles.csv"):
            if r["test"] in routes:
                key = case_key(r)
                tag = r["test"], key[0]
                if tag in seen:
                    raise ValueError("Duplicate encounter")
                seen.add(tag)
                routes[r["test"]][key] = r
        if not routes[control] or routes[control].keys() != routes[study].keys():
            raise ValueError("Control and study must have the same test setups")
        for key in routes[control]:
            trial, slot_name, dx, dy, weapon = key
            if slot_name not in index:
                continue
            slot = index[slot_name]
            picked = match(slot, types[study])
            if picked:
                first = types[study][1][slot_name][0]
                for want, have in zip(flags, model.flags):
                    if want & ghoul2.TURN_FROM and not (
                            have & ghoul2.TURN_FROM and len(original.packed) <= have >> 16 <= first):
                        raise ValueError("Missing appended-frame interpolation")
            paths = {}
            for name, take in ((control, "ja"), (study, picked)):
                if not take:
                    continue
                row = routes[name][key]
                read = capture(row, blades[name, trial, slot_name], slot["times"][slot_name])
                if read:
                    paths[take] = read
            if "ja" not in paths:
                continue
            guards = {int(routes[n][key].get("guard", -1)) for n in (control, study)}
            if len(guards) != 1 or not guards.issubset({-1, 0, 1, 2, 3}):
                raise ValueError("Different or unknown defensive setups")
            case = dict(trial=trial, forward=dx, left=dy, target=weapon, paths=paths,
                        control=control, guard=guards.pop())
            group_capture(traces[slot_name], case)
        audit.append(dict(control=control, study=study, pack=types[study][2],
                          samples=digest(folder / "blade-poses.csv"), cases=digest(folder / "styles.csv")))
    # Prefer the same distances across panes. Show differences before matches.
    def score(encounter):
        paths = encounter["paths"]
        results = {bool(r["beforeReady"]) for r in paths.values() if r["beforeReady"] is not None}
        return len(results), len(paths), bool(paths["ja"]["beforeReady"]), -encounter["trial"]
    for items in traces.values():
        items.sort(key=score, reverse=True)
    return dict(catalogId=catalog["catalogId"], traces=traces, captures=audit)


def receipt_rows(book, traces):
    """One row per evidenced JA or proposed take, never zero-fill missing paths."""
    for slot in book["slots"]:
        labels = {"ja": slot["id"]}
        labels.update({take["packedSha256"]: take["source"] for take in slot["candidates"]})
        for case in traces.get(slot["id"], ()):
            control = case["paths"]["ja"]["beforeReady"]
            for key, path in case["paths"].items():
                before = path["beforeReady"]
                change = ""
                if key != "ja" and control is not None and before is not None:
                    change = "unchanged" if bool(before) == bool(control) else "added" if before else "lost"
                yield dict(slot=slot["id"], trial=case["trial"], control=case["control"], source=labels[key],
                           take=key, forward=case["forward"], left=case["left"], guard=case["guard"],
                           weapon=case["target"], blade_samples=len(path["points"]), ready_ms=path["recovery"],
                           first_before_ready_ms=path["first"] if before else None, first_move=path["firstMove"],
                           before_ready=before, after_ready=path["afterReady"], damage_observed=path["damage"],
                           hit_or_miss_change=change)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("base", type=Path)
    parser.add_argument("review", type=Path)
    parser.add_argument("runs", type=Path)
    parser.add_argument("--compare", action="append", nargs=3, required=True,
                        metavar=("STYLE_REPORT", "STOCK_RUN", "STUDY_RUN"))
    args = parser.parse_args()
    base = ja.JaBase(str(args.base))
    try:
        book = json.loads((args.review / "catalog.json").read_text(encoding="utf-8-sig"))
        if book["catalogId"] != ja_library.sha(ja_library.as_json(
                {k: v for k, v in book.items() if k != "catalogId"}).encode()):
            raise ValueError("Stale catalog")
        cases = [(Path(folder), a, b) for folder, a, b in args.compare]
        result = compare(book, base, args.runs, cases)
        if not result["traces"]:
            raise ValueError("No matching control samples")
        target = args.review / "contacts.json"
        target.write_text(json.dumps(result, separators=(",", ":"), allow_nan=False), encoding="utf-8")
        rows = list(receipt_rows(book, result["traces"]))
        with (args.review / "damage-by-take.csv").open("w", encoding="utf-8-sig", newline="") as out:
            writer = csv.DictWriter(out, fieldnames=rows[0])
            writer.writeheader()
            writer.writerows(rows)
        print(len(result["traces"]), "slots with server measurements")
    finally:
        base.close()


if __name__ == "__main__":
    main()
