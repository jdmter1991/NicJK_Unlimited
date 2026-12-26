"""Audit held movement keys and block/jump in a captured native PC session.

The key trace comes from immediately after CL_CreateCmd, before a local
server or the network can alter a command. Count only uninterrupted pairs
on the same side of each axis. A diagonal contributes to both of its axes.
A dash here is a separate, controller-driven replay, never a keyboard trial.
"""
import argparse
import csv
import json
from collections import Counter
from pathlib import Path


AXES = (("F", "B", "f", 1), ("B", "F", "f", -1), ("L", "R", "r", -1),
        ("R", "L", "r", 1), ("D", "U", "u", -1), ("U", "D", "u", 1))
OLD, NEW = "1110011", "0101111111111111"
RUN_SUBSTITUTES = {"Grievous", "GrievBGuard"}


def audit(commands):
    by_key = {key: Counter() for key, *_ in AXES}
    chord = Counter()
    prior = None
    samples = 0
    for cmd in commands:
        if None in cmd or None in cmd.values():
            raise ValueError("Incomplete keyboard sample")
        if cmd["rots"] != "1":
            prior = None
            continue
        samples += 1
        if cmd["U"] == cmd["D"] == "1":
            chord["count"] += 1
            if int(cmd["buttons"]) & 65536 and int(cmd["u"]) > 0:
                chord["sent"] += 1
        if prior is not None and int(cmd["cmd"]) == int(prior["cmd"]) + 1:
            for key, opposite, axis, sign in AXES:
                if prior[key] == cmd[key] == "1" and prior[opposite] == cmd[opposite] == "0":
                    stats = by_key[key]
                    stats["held"] += 1
                    stats["same_ms"] += int(cmd["dt"]) == 0
                    value = sign * int(cmd[axis])
                    stats["dropped"] += value == 0
                    stats["reversed"] += value < 0
        prior = cmd
    if not samples or not any(by_key.values()):
        raise ValueError("No consecutive held native keys")
    return dict(samples=samples, chords=chord["count"], sent=chord["sent"],
                **{k: sum(q[k] for q in by_key.values()) for k in ("held", "same_ms", "dropped", "reversed")},
                axes=by_key)


def dash_pairs(entries):
    """Report one row per actor, direction and setup tested with both pulse patterns."""
    pairs = {}
    for trial in entries:
        pulse = trial["pulses"]
        if pulse not in (OLD, NEW):
            continue
        key = tuple(trial[k] for k in ("cls", "case", "x", "y"))
        times = pairs.setdefault(key, {})
        if pulse in times:
            raise ValueError(f"Two identical controller requests for {key}")
        # A class may rename ForceRun, for example Yoda_ForceRun.
        times[pulse] = next((tick for name, tick, duration in trial["moves"]
                             if name.endswith("ForceRun") and tick >= 0 and duration > 0), None)
    if not pairs:
        raise ValueError("No controller requests")
    for key, pair in sorted(pairs.items()):
        if set(pair) != {OLD, NEW}:
            raise ValueError(f"Unpaired controller input for {key}")
        body, start, x, y = key
        yield dict(actor=body, start=start, x=x, y=y, supported=body not in RUN_SUBSTITUTES,
                   old_tick=pair[OLD], new_tick=pair[NEW])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("captures", nargs="+", type=Path)
    parser.add_argument("--replays", nargs="+", type=Path)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    by_test = {}
    for home in args.captures:
        if home.name in by_test:
            raise ValueError("Duplicate recording name")
        with (home / "key.csv").open(newline="", encoding="utf-8-sig") as file:
            item = by_test[home.name] = audit(csv.DictReader(file))
        print(home.name, item["dropped"], "lost of", item["held"], item["reversed"], "reversed,",
              item["sent"], "/", item["chords"], "chords sent")
    (args.output / "inputs.json").write_text(json.dumps(by_test, indent=2) + "\n", encoding="utf-8")
    if args.replays:
        rows = list(dash_pairs(t for p in args.replays for t in json.loads(p.read_text(encoding="utf-8-sig"))))
        with (args.output / "dash.csv").open("w", newline="", encoding="utf-8-sig") as file:
            writer = csv.DictWriter(file, rows[0])
            writer.writeheader()
            writer.writerows(rows)
        eligible = [r for r in rows if r["supported"]]
        print(len(eligible), "supported requests,", sum(r["old_tick"] is not None for r in eligible),
              "previous,", sum(r["new_tick"] is not None for r in eligible), "current,",
              len(rows) - len(eligible), "use a different RunF")


if __name__ == "__main__":
    main()
