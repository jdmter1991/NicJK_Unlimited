"""Report timing in the compiled ROTS interpreter for a neutral, forced entry.

This test is intentionally distinct from playback of captured fights. Each
case starts fresh with no opponent, enters one named sequence at zero and
lets its program run at 60 Hz. A request can be substituted, rejected, or
end immediately (for example if it needs a partner). Never label the
substitution as the requested move. The volume mask describes contact
eligibility only. This probe cannot measure landed damage.
"""
import argparse
from collections import Counter
import csv
import hashlib
import io
import itertools
import json
import math
from pathlib import Path
import subprocess
import tempfile


def table(path):
    with path.open(encoding="utf-8-sig", newline="") as fp:
        return list(csv.DictReader(fp))


def save(path, rows):
    fields = list(dict.fromkeys(k for row in rows for k in row))
    with path.open("w", encoding="utf-8-sig", newline="") as fp:
        out = csv.DictWriter(fp, fieldnames=fields)
        out.writeheader()
        out.writerows(rows)


def read_cases(library, catalog, complete):
    index = {r["path"].casefold(): r for r in table(library / "clips.csv")}
    viewed = {c["source"] for s in catalog["slots"] for c in [s["current"]] + s["candidates"]}
    for ref in table(library / "gameplay.csv"):
        key = ref["path"].casefold()
        attack = any(e["action"] in ("AttackWindowHand", "DamageTarget", "SpawnAttack", "WeaponAttack")
                     for e in json.loads(ref["events"]))
        if ref["clip"].lower() not in viewed and not (attack and (complete or ref["actor"] == "Yoda")):
            continue
        if key and key not in index:
            raise ValueError(f"{key} missing from the index")
        ticks = int(index[key]["ticks"]) if key else 0
        # The limit bounds repeats and variable-length branches. The final
        # row distinguishes a cap from a transition into the next move.
        yield ref, ticks, max(96, 3 * ticks + 12)


def run(program, data, requests, path):
    lines = []
    for r, ticks, count in requests:
        if not (r["actor"].replace("_", "").isalnum() and r["sequence"].replace("_", "").isalnum()):
            raise ValueError(f"Unknown control syntax for {r['actor']} {r['sequence']}")
        lines.extend(["fighter " + r["actor"], "at 0 0 0 0", "enter " + r["sequence"] + " 0"])
        lines.extend(["t 0 0 0 0"] * count)
    path.write_text("\n".join(lines) + "\n", encoding="ascii")
    proc = subprocess.run([program, data, "play", path], capture_output=True, timeout=100)
    if proc.returncode:
        # Keep a bad slot local to its row. Never silently omit the others.
        if len(requests) == 1:
            yield requests[0], [], proc.stderr.decode(errors="replace").strip()[-320:]
            return
        middle = len(requests) // 2
        for items in (requests[:middle], requests[middle:]):
            yield from run(program, data, items, path)
        return
    rows = (r for r in csv.DictReader(io.StringIO(proc.stdout.decode())) if r["tick"] != "tick")
    for item in requests:
        trace = list(itertools.islice(rows, item[2]))
        if len(trace) != item[2]:
            raise RuntimeError("C fixture produced a truncated recording")
        yield item, trace, ""
    if next(rows, None):
        raise RuntimeError("C fixture produced extra rows")


def elapsed(n):
    return round(n * 1000 / 60, 3)


def ranges(trace, field):
    episodes = []
    for on, where in itertools.groupby(enumerate(trace), lambda pair: bool(int(pair[1][field], 16))):
        group = list(where)
        if on:
            a, b = group[0], group[-1]
            episodes.append([a[0], b[0], float(a[1]["frame"]), float(b[1]["frame"])])
    return episodes


def assess(item, trace, error):
    ref, ticks, limit = item
    result = {k: ref[k] for k in ("actor", "slot", "sequence", "function", "clip", "path", "speed")}
    result.update(asset_ticks=ticks, observations=int(ref["observations"]), result="failed", diagnostic=error)
    if not trace:
        return result, []
    first = trace[0]
    result.update(ran=first["seq"], motion=first["clip"], result="other entry")
    if first["seq"] != ref["sequence"] or first["clip"].split("/")[-1].casefold() != ref["clip"].casefold():
        return result, []
    rows = list(itertools.takewhile(lambda r: r["starts"] == first["starts"] and r["seq"] == first["seq"], trace))
    n = len(rows)
    ended = n < limit
    left = trace[n] if ended else rows[-1]
    result.update(result="changed sequence" if ended else "limit", ticks=n,
                  next_sequence=left["seq"] if ended else "",
                  entry_to_exit_ms=elapsed(n) if ended else "", last_sample_ms=elapsed(n - 1),
                  first_frame=float(first["frame"]), final_frame=float(rows[-1]["frame"]),
                  min_rate=min(float(t["speed"]) for t in rows), max_rate=max(float(t["speed"]) for t in rows),
                  airborne=sum(int(t["air"]) for t in rows),
                  max_z=max(float(t["z"]) for t in rows),
                  net_travel=round(math.hypot(float(left["x"]), float(left["y"])), 4))
    for k in ("blades", "limbs"):
        episodes = ranges(rows, k)
        result[k + "_ticks_frames"] = json.dumps(episodes, separators=(",", ":"))
        result[k + "_active_ticks"] = sum(b - a + 1 for a, b, _, _ in episodes)
        if episodes:
            result[k + "_start_ms"] = elapsed(episodes[0][0])
            result[k + "_end_ms"] = elapsed(episodes[-1][1] + 1)
            result[k + "_recovery_ms"] = elapsed(n - episodes[-1][1] - 1) if ended else ""
    return result, rows

def passages(ref, trace, choices):
    if not trace:
        return
    for candidate in choices.get(ref["path"].casefold(), []):
        a, b = candidate["first"], candidate["last"]
        indices = [i for i, t in enumerate(trace) if a <= float(t["frame"]) <= b]
        yield dict(actor=ref["actor"], sequence=ref["sequence"], candidate=candidate["id"],
                   source=candidate["source"], requested_slot=candidate["slot"],
                   first=a, last=b, samples=len(indices), samples_ms=elapsed(len(indices)),
                   cut_ms=candidate["targetMs"], blade_ticks=sum(
                       int(trace[i]["blades"], 16) != 0 for i in indices),
                   first_entry=indices[0] if indices else "", last_entry=indices[-1] if indices else "",
                   airborne=sum(int(trace[i]["air"]) for i in indices))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("program", "data", "inventory", "catalog", "output"):
        parser.add_argument(name, type=Path)
    parser.add_argument("--all", action="store_true", help="include all slots with a contact operation")
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    catalog = json.loads(args.catalog.read_text(encoding="utf-8-sig"))
    chosen = {}
    for panel in catalog["slots"]:
        for candidate in panel["candidates"]:
            chosen.setdefault(candidate["path"].casefold(), []).append(candidate)
    cases = list(read_cases(args.inventory, catalog, args.all))
    if not cases:
        raise ValueError("No matching sequences")
    results, details = [], []
    with tempfile.TemporaryDirectory(dir=args.output) as tmp:
        for i in range(0, len(cases), 24):
            for spec, trace, error in run(args.program, args.data, cases[i:i + 24], Path(tmp) / "enter.moves"):
                result, rows = assess(spec, trace, error)
                results.append(result)
                details.extend(passages(result, rows, chosen))
    save(args.output / "sequence-times.csv", results)
    save(args.output / "source-windows.csv", details)
    stats = dict(count=len(results), requested=Counter(r["result"] for r in results),
                 paths=len(details), catalog=catalog["catalogId"],
                 program=hashlib.sha256(args.program.read_bytes()).hexdigest(),
                 data=hashlib.sha256(args.data.read_bytes()).hexdigest())
    (args.output / "timing-input.json").write_text(json.dumps(stats, indent=2), encoding="utf-8")
    print(stats["count"], dict(stats["requested"]), len(details), "candidate windows")


if __name__ == "__main__":
    main()
