"""Verify the command-by-command JA movement fixtures. No game files needed.

Run 'python check_ja.py evidence' from the extracted JA test report. The
raw command tables are from local multiplayer servers. Schema 1 uses the
first positive attack bit in each four-second trial and the final buttonless
jump. Tests stop after recovery. Keep the pre-fix failure as a positive
control, otherwise a missing sidecar can make a broken test look green.
"""
import argparse
import csv
from collections import defaultdict
import json
import math
from pathlib import Path


def require(ok, message):
    if not ok:
        raise ValueError(message)


def table(file):
    with file.open(encoding="utf-8-sig", newline="") as src:
        return list(csv.DictReader(src))


def xyz(r, prefix=""):
    return [float(r[prefix + ax]) for ax in "xyz"]


def relative(r, start):
    return [p - o for p, o in zip(xyz(r), xyz(start))]


def airborne(rows, sky):
    windows = []
    for r in rows:
        t = int(r["t"]) - int(rows[0]["t"])
        if int(r["ground"]) == sky:
            if not windows or len(windows[-1]) == 2:
                windows.append([t])
        elif windows and len(windows[-1]) == 1:
            windows[-1].append(t)
    return windows


def parse(folder, case, names):
    path = folder / "raw" / case["run"]
    rows = [r for r in table(path / "flight-server.csv") if r["id"] == "0"]
    onsets = []
    last = -4000
    for i, record in enumerate(rows):
        if int(record["buttons"]) & 1:
            t = int(record["t"])
            if t - last > 360:
                onsets.append(i)
            last = t
    label = case["run"]
    require(len(onsets) == 20, f"{label} wanted 20 attacks, saw {len(onsets)}")
    at = int(rows[onsets[-1]]["t"]) + 3000
    jump = next((i for i, r in enumerate(rows)
                 if int(r["t"]) > at and int(r["u"]) > 0), None)
    require(jump is not None, f"{label} missing no-attack jump")
    onsets.append(jump)
    trials = []
    for i, start in enumerate(onsets):
        r = rows[start]
        cmd = int(r["t"])
        name = f"{label} {names[i]}"
        require(start and int(rows[start-1]["t"]) == cmd - 8, f"{name} missing origin")
        require(r["bot"] == "1" and r["native"] == "0", f"{name} invalid combatant")
        require(int(r["root"]) == case["sidecar"], f"{name} wrong movement data")
        span = []
        for s in rows[start:]:
            delta = int(s["t"]) - cmd
            require(delta == 8 * len(span), f"{name} command gap at {delta}")
            require(int(s["hp"]) > 0, f"{name} fighter died")
            span.append(s)
            if i == 20:
                if delta >= 1600:
                    break
            elif delta > 90 and int(s["wt"]) <= 0 and int(s["mv"]) in (0, 1):
                break
        finish = 8 * (len(span) - 1)
        require(90 < finish < 2900 and (finish == 1600 if i == 20 else
                (int(span[-1]["wt"]) <= 0 and int(span[-1]["mv"]) in (0, 1))),
                f"{name} incomplete recovery")
        require(i < 20 or not any(int(s['buttons']) & 1 for s in span),
                f"{name} buttonless control was contaminated")
        init = rows[start - 1]
        air = airborne(span, case["sky"])
        require(all(len(w) == 2 for w in air) or i == 10, f"{name} cut air interval")
        trials.append(dict(rows=span, origin=init, air=air, elapsed=finish, command=cmd))
    return trials


def compare(ref, actual, label, name, strict, tol):
    a, b = ref["rows"], actual["rows"]
    error = f"{label} {name}"
    require(len(a) == len(b), f"{error} recovery differs")
    pos = vel = 0.0
    for j, (l, r) in enumerate(zip(a, b)):
        for field in ("f", "r", "u", "buttons", "style", "wt", "gravity"):
            require(int(l[field]) == int(r[field]), f"{error} {field} at {j*8} ms")
        vel = max(vel, math.dist(xyz(l, 'v'), xyz(r, 'v')))
        pos = max(pos, math.dist(relative(l, ref['origin']), relative(r, actual['origin'])))
    if strict:
        require(ref["air"] == actual["air"], f"{error} air intervals differ")
        require(pos <= tol and vel <= 0.0001, f"{error} origin Δ{pos:g} velocity Δ{vel:g}")
    return pos, vel


def blade_groups(folder, case, trials):
    # Compare every interior segment where the engine's subdivision agrees.
    # A single saber bot has one main blade. Dual/staff real-weapon runs
    # are additional tests, independent of this input fixture.
    groups = defaultdict(list)
    for r in table(folder / "raw" / case["run"] / "blade.csv"):
        if (r['id'], r['saber'], r['blade'], r['interp']) == ('0', '0', '0', '0'):
            groups[int(r['t'])].append(r)
    result = []
    for trial in trials[:10]:
        start = trial['command']
        # The first ten cases cover the complete first attack. LS_READY
        # on the cartwheels must be delimited by the weapon timer.
        main = trial['rows'][0]['mv']
        stop = next((int(r['t']) for r in trial['rows'] if r['mv'] != main),
                    start + trial['elapsed'])
        origin = xyz(trial['origin'])
        parts = {}
        for t, segments in groups.items():
            if start <= t < stop:
                parts[t - start] = [
                    [float(s[prefix + axis]) - x for axis, x in zip('XYZ', origin)]
                    for s in segments for prefix in ('base', 'tip')]
        result.append(parts)
    return result


def compare_blades(ref, got, names, name):
    total = 0
    worst = 0.0
    for i, (left, right) in enumerate(zip(ref, got)):
        label = f"{name} {names[i]}"
        require(left and left.keys() == right.keys(), f"{label} missing trace")
        for t in left:
            require(len(left[t]) == len(right[t]), f"{label} different sweep count at {t}")
            total += len(left[t]) // 2
            for a, b in zip(left[t], right[t]):
                worst = max(worst, math.dist(a, b))
    require(worst <= .001, f"{name} main blade drift {worst:g}")
    return f"{total} blade segments, max difference {worst:.5f}"


def run(folder):
    config = json.loads((folder / "cases.json").read_text(encoding="utf-8"))
    require(config.get("schema") == 1, "Wrong schema")
    names = config["labels"]
    require(len(names) == 21, "Missing test labels")
    cases = config["builds"]
    baseline = cases[0]
    require(baseline["kind"] == "prior", "First build must be the prior integration")
    ref = parse(folder, baseline, names)
    require(xyz(ref[0]["rows"][0], "v") == [300, 0, 280], "Unexpected strong impulse")
    require(ref[0]["air"] == [[0, 760]], "Unexpected strong launch")
    require(xyz(ref[1]["rows"][0], "v") == [150, 0, 400] and
            ref[1]["air"] == [[0, 1072]], "Unexpected flip")
    require(not ref[2]["air"] and not ref[11]["air"], "Ground attack became airborne")
    require(ref[-1]["air"], "Buttonless jump stayed grounded")
    kinds = [c["kind"] for c in cases]
    require({"prior", "reference", "before", "stock", "converted"} <= set(kinds),
            "Missing build group")
    reference_blades = blade_groups(folder, baseline, ref)
    for case in cases[1:]:
        label = case["run"]
        trials = parse(folder, case, names)
        corrected = case["kind"] != "before"
        tol = .006 if case["kind"] == "reference" else .0001
        worst = [compare(a, b, label, name, corrected, tol)
                 for a, b, name in zip(ref, trials, names)]
        if not corrected:
            require(xyz(trials[0]["rows"][1], "v") == [0, 0, -6] and
                    trials[0]["air"][0] == [0, 80] and worst[0][0] > 150,
                    f"{label} missing pre-fix DFA failure")
            require(worst[2][0] > 29 and sum(p > 1 for p, _ in worst[12:19]) == 5,
                    f"{label} lunge or yellow regression no longer reproduced")
        if case["kind"] in {"converted", "stock"}:
            print(label, compare_blades(reference_blades, blade_groups(folder, case, trials), names, label))
        print(f"{label:14} {len(trials)} cases, {sum(len(s['rows']) for s in trials)} commands,"
              f" max origin difference {max(p for p, _ in worst):.5f}   "
              + ("matches" if corrected else "expected failure reproduced"))
    differences = table(folder / "movement-differences.csv")
    for case in cases[1:]:
        label = case["run"]
        stats = [r for r in differences if r["test"] == label]
        require([r["task"] for r in stats] == names[:-1], f"{label} missing comparisons")
        for r in stats:
            require(r["complete"] == "True" and r["same_force"] == "True" and
                    r["same_ready"] == "True" and int(r["move_differences"]) == 0,
                    f"{label} move, Force or timing changed on {r['task']}")
        if case["kind"] in {"converted", "stock"}:
            for r in stats[:10]:
                require(int(r["checked_segments"]) > 0 and
                        not int(r["sweep_count_changed"]) and
                        float(r["max_segment_delta"]) <= .001,
                        f"{label} special blade drift on {r['task']}")
    print("JA movement checks passed. Target damage and live prediction are separate reports.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path, help="Extracted evidence folder")
    run(parser.parse_args().folder)
