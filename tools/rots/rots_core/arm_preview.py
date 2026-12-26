"""Show the correction alone on identical source frames in the shared JA viewer."""
import argparse
from collections import defaultdict
import csv
import hashlib
import json
from pathlib import Path

import numpy as np

from . import ja, ja_audit, ja_review
from .game import Game


def screened(rows, book):
    """Cover every reviewed clip and a small set of extreme measurements."""
    uses = defaultdict(list)
    for p in book["slots"]:
        for c in p["candidates"]:
            uses[c["path"].casefold()].append(p["id"])
    by_path = {r["path"].casefold(): r for r in rows if r["status"] == "measured"}
    if set(uses) - set(by_path):
        raise ValueError("Missing arm audit on a reviewed take")
    for field in ("legacy_anchor_err", "legacy_primary_error", "legacy_support_worst",
                  "legacy_at_full_reach", "fit_at_full_reach"):
        for name in sorted(by_path, key=lambda n: -float(by_path[n][field] or 0))[:2]:
            uses.setdefault(name, [])
    return [(by_path[name], target) for name, target in uses.items()]


def readout(q):
    """Worst side per key. A released hand has no secondary grip requirement."""
    return [[round(float(q[k][frame]), 4)
             for k in ("anchor_err", "shoulder_err", "primary_error", "reach")] +
            [round(float(q["secondary_error"][frame]), 4) if close else None]
            for frame, close in enumerate(q["supported"])]


def compare(fighter, row, targets, clips):
    name, n = row["clip"], int(row["ticks"])
    source = fighter.paths[name]
    if (source.casefold() != row["path"].casefold() or
            hashlib.sha256(fighter.game.read(source)).hexdigest() != row["sha256"]):
        raise ValueError("Source changed for " + name)
    grip = fighter.mover.grip_fit
    fighter.mover.grip_fit = None
    try:
        old = fighter._converted(name, False, np.arange(n))
    finally:
        fighter.mover.grip_fit = grip
    new = fighter._converted(name, False, np.arange(n))
    if n < 2 or new.hands not in ("r", "lr") or old.hands != new.hands:
        raise ValueError("Unexpected grip " + name)
    out = dict(set=row["body"], set_id=name, path=source, sourceHash=row["sha256"],
               style="Dual" if new.hands == "lr" else "Single",
               family="Reviewed source" if targets else "Diagnostic", density=1,
               status="Arm calibration", configured_models=" ".join(targets),
               usage=row["sequences"], samples=[])
    ms = (n - 1) * 1000 / 60
    for side, field, prefix, data in [("first", "ja_", "legacy_", old), ("second", "set_", "fit_", new)]:
        key = side + "/" + name
        q = ja_audit.inspect_pose(fighter, data.final, fighter.mover.support)
        for k in ("anchor_err", "shoulder_err", "primary_error", "reach"):
            if abs(float(q[k].max()) - float(row[prefix + k])) > .0001:
                raise ValueError("Stale arm evidence " + name + " " + k)
        clips[key] = ja_review.motion(key, fighter.humanoid, fighter.hilts, data.final, ms, left=True)
        out[side] = key
        out[field + "duration_ms"] = ms
        out[field + "start"], out[field + "end_inclusive"], out[field + "fps"] = 0, n - 1, 60
        out["samples"].append(readout(q))
    return out


def build(game, base, audit, book):
    with audit.open(encoding="utf-8-sig", newline="") as src:
        work = screened(list(csv.DictReader(src)), book)
    clips, pairs, rigs = {}, [], {}
    for row, targets in work:
        body = row["body"]
        if body not in rigs:
            rigs[body] = ja.Fighter(game, base, body, fit_arms=True)
        pairs.append(compare(rigs[body], row, targets, clips))
    data, images = ja_review.stock_model(base, next(iter(rigs.values())).humanoid)
    return dict(pairs=pairs), dict(calibration=True, clips=clips, body=data, pictures=images)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("extracted", "base", "audit", "catalog", "output"):
        parser.add_argument(name, type=Path)
    parser.add_argument("--cache")
    parser.add_argument("--page-only", action="store_true")
    a = parser.parse_args()
    a.output.mkdir(exist_ok=True, parents=True)
    pack = a.output / "arms.json"
    if a.page_only:
        catalog, material = json.loads(pack.read_text(encoding="utf-8"))
    else:
        game, base = Game(str(a.extracted), a.cache), ja.JaBase(str(a.base))
        try:
            book = json.loads(a.catalog.read_text(encoding="utf-8-sig"))
            catalog, material = build(game, base, a.audit, book)
        finally:
            base.close()
            game.close()
        pack.write_text(json.dumps([catalog, material], separators=(",", ":"), allow_nan=False), encoding="utf-8")
    print(len(catalog["pairs"]), "before and after comparisons")
    ja_review.save_page(a.output, catalog, material, tool="md", name="Arm calibration.html")


if __name__ == "__main__":
    main()
