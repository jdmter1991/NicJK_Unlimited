"""Check the packed joins of JA attacks, turns and recoveries in playback order."""
import argparse
import csv
from pathlib import Path

import numpy as np

from check_motion import read_library
from rots_core import ghoul2, ja, ja_blend
from rots_core import ja_motion as motion


def routes(rows, character, phases=True):
    """Expand direction abbreviations, leaving named actions and turn slots intact."""
    count = 0

    def name(style, attack):
        if attack.startswith("BOTH_"):
            return attack
        if attack not in ja_blend.STARTS.values():
            raise ValueError("Unknown attack direction " + attack)
        return f"BOTH_A{style}_{attack}"

    for line, row in enumerate(rows, 2):
        if row.get("Character") != character:
            continue
        try:
            style = int(row["Style"])
            if not 1 <= style <= 7:
                raise ValueError
            left, right, turn = row["First attack"], row["Follow up"], row["Turn"]
            if not left or not right or not turn:
                raise ValueError
        except (KeyError, TypeError, ValueError):
            raise ValueError(f"Incomplete route or style at CSV line {line}") from None
        before, after = name(style, left), name(style, right)
        yield before, turn, after
        if phases:
            guard = style if style >= 6 else 1
            for attack, cut in ((left, before), (right, after)):
                if not attack.startswith("BOTH_"):
                    yield (f"BOTH_S{style}_S{guard}_{attack[:2]}", cut,
                           f"BOTH_R{style}_{attack[3:]}_S{guard}")
        count += 1
    if not count:
        raise ValueError("No matching routes for " + character)


def inspect(sk, cfg, chains):
    """The last and first keys are compared separately from the travel on either side."""
    rig = motion.Rig(sk)
    edges = {}
    for path in chains:
        if len(path) < 2:
            raise ValueError("A chain needs at least two slots")
        for a, b in zip(path, path[1:]):
            edges[a, b] = edges.get((a, b), 0) + 1
    if not edges:
        raise ValueError("No animation joins requested")
    keys = sorted({slot for edge in edges for slot in edge})
    absent = [key for key in keys if key not in cfg]
    if absent:
        raise ValueError("Missing animation slots: " + ", ".join(absent))
    slots = {key: rig.read(cfg[key]) for key in keys}
    # Compute transforms once for reused cut endpoints. Grouping by absolute
    # index also handles aliases and JA ranges played in the opposite direction.
    selected = sorted({int(i) for idx, _ in slots.values() for i in (idx[0], idx[-1])})
    lookup = {f: i for i, f in enumerate(selected)}
    world = sk.world(selected)
    groups = {"arm": rig.ids(motion.ARMS), "leg": rig.ids(motion.LEGS)}
    pivots = {"wrist": rig.ids(["hand"]), "elbow": rig.ids(["radius"]), "foot": rig.ids(["talus"])}
    tags = [rig.n[s + "hang_tag_bone"] for s in "rl" if s + "hang_tag_bone" in rig.n]
    rows = []
    for (a, b), frequency in edges.items():
        first, dt1 = slots[a]
        second, dt2 = slots[b]
        src, dst = int(first[-1]), int(second[0])
        x, y = world[lookup[src]], world[lookup[dst]]
        diff = motion.norm(y[..., 3] - x[..., 3])
        around = [first[-2] if len(first) > 1 else src, src, dst, second[1] if len(second) > 1 else dst]
        local = ghoul2.unpack(sk.packed[around])[..., :3]
        delta = np.degrees(ja_blend.logs(local[1:] @ motion.transpose(local[:-1])))
        jump = motion.norm(delta[1])
        # Do not invent a 17 ms transition time across different clips.
        # Compare velocities before and after the boundary on their own clocks.
        velocity = motion.norm(delta[2] * (motion.TURN / dt2) - delta[0] * (motion.TURN / dt1))
        row = dict(previous=a, following=b, occurrences=frequency, last_key=src, first_key=dst,
                   outgoing_ms=dt1, incoming_ms=dt2, exact=int(np.array_equal(sk.packed[src], sk.packed[dst])))
        for group, ids in groups.items():
            row[group + "_gap_deg"] = round(float(jump[ids].max()), 5)
            row[group + "_gap_bone"] = sk.names[ids[jump[ids].argmax()]] if row[group + "_gap_deg"] else ""
            row[group + "_speed_change"] = (round(float(velocity[ids].max()), 5)
                                             if min(len(first), len(second)) > 1 else "")
            row[group + "_change_bone"] = (sk.names[ids[velocity[ids].argmax()]]
                                            if row[group + "_speed_change"] else "")
        for group, ids in pivots.items():
            row[group + "_gap"] = round(float(diff[ids].max()), 5)
        row["tag_gap"] = round(float(diff[tags].max()), 5) if tags else ""
        row["tag_turn_deg"] = (round(float(motion.angles(y[tags, :, :3] @
                                                       motion.transpose(x[tags, :, :3])).max()), 5)
                               if tags else "")
        rows.append(row)
    return rows


def main(args=None):
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("input", type=Path, help="Local PK3 or JA skeleton directory")
    cli.add_argument("report", type=Path, help="New CSV for measured joins")
    cli.add_argument("--chain", action="append", nargs="+", default=[], metavar="SLOT",
                     help="Ordered animation slots. Repeat for more paths")
    cli.add_argument("--routes", type=Path, help="CSV of attack and turn assignments")
    cli.add_argument("--character", help="Exact Character entry to take from the routes")
    cli.add_argument("--turns-only", action="store_true", help="Skip automatic start and return checks")
    cli.add_argument("--exact", action="store_true", help="Fail after writing the report if any endpoint differs")
    opts = cli.parse_args(args)
    if bool(opts.routes) != bool(opts.character) or (opts.turns_only and not opts.routes):
        cli.error("--routes and --character go together. --turns-only applies to routes")
    if opts.report.suffix.lower() != ".csv" or opts.report.exists() or not opts.report.parent.is_dir():
        cli.error("Use a new CSV in an existing folder")
    paths = opts.chain
    if opts.routes:
        with opts.routes.open(encoding="utf-8-sig", newline="") as f:
            paths.extend(routes(csv.DictReader(f), opts.character, not opts.turns_only))
    if not paths:
        cli.error("Supply a chain or a route sheet")
    gla, text = read_library(opts.input)
    rows = inspect(ghoul2.SkeletonFile.read(gla), ja.read_animations(text.decode("latin1")), paths)
    with opts.report.open("x", encoding="utf-8", newline="") as stream:
        writer = csv.DictWriter(stream, list(rows[0]))
        writer.writeheader()
        writer.writerows(rows)
    matched = sum(row["exact"] for row in rows)
    print("Distinct joins", len(rows), "exact", matched, "different", len(rows) - matched)
    if opts.exact and matched != len(rows):
        raise SystemExit(1)


if __name__ == "__main__":
    main()
