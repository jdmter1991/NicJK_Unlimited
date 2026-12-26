"""Audit the source, stored pose rate and JA combat clock separately.

This is a read-only comparison of *every* stock entry in each installed
converted set. It neither implies that a set is selected nor changes it.
The optional proposal table uses the exact per-key retiming in a review.
"""
import argparse
from collections import Counter, defaultdict
import csv
import json
import math
from pathlib import Path
import re
import zipfile

from . import audit_md, inventory, ja, ja_review, restore_specials

# All seven numbered groups, including the active reactions. Negative
# bounce playback still uses the stored step, as in BG_SaberMovePace.
FAMILIES = {"Start", "Directional attack", "Transition", "Return", "Bounce", "Deflection"}


def nominal(span):
    if not span or not span[3]:
        return ""
    return round(1000 * span[1] / abs(span[3]), 3)


def fields(prefix, span):
    values = dict(first="", keys="", loop="", fps="", nominal_ms="", frame_ms="", span_ms="")
    if span and span[3]:
        step = math.ceil(1000 / abs(span[3]))
        values.update(first=span[0], keys=span[1], loop=span[2], fps=span[3],
                      nominal_ms=nominal(span), frame_ms=step, span_ms=span[1] * step)
    return {prefix + k: v for k, v in values.items()}


def model_parts(text):
    """Match the exporter sections. An unchanged name can be a new bridge."""
    result = {}
    kind = "mapped"
    for line in text.splitlines():
        if line.startswith("// Jedi Academy's own, fitted"):
            kind = "fitted"
        elif line.startswith("// as in Jedi Academy"):
            kind = "JA"
        elif line.startswith("// moves of NicJK"):
            kind = "extension"
        elif line.startswith(("BOTH_", "LEGS_", "TORSO_", "FACE_")):
            result.setdefault(line.split()[0], kind)
    return result


def motions(text):
    flags = {}
    joined = False
    for line in text.splitlines():
        words = line.split("//")[0].split()
        if words and words[0] == "joined":
            joined = True
        if words and words[0] == "anim":
            flags[words[1]] = " ".join(words[2:])
    return flags, joined


def clip_lengths(text):
    out = {}
    step = ja.STEP
    for line in text.splitlines():
        parts = line.split("//")[0].split()
        if not parts:
            continue
        if parts[0] == "step":
            step = int(parts[1])
        else:
            out[parts[0]] = tuple(int(v) for v in parts[1:4])
    return out, step


def source_fields(entry, clips, step, uses):
    # Clip names are local to the set. A lifted passage duplicates a
    # source with a different lower-body treatment at pack time.
    record = dict(clip="", requested_start="", requested_end="", lifted="", backwards="",
                  clip_ticks="", source_first="", source_last="", source_span_ms="",
                  source_duration_ms="", original_base_speeds="", sequences="", paths="")
    if not entry:
        return record
    stem = entry["clip"]
    key = stem + ("_lifted" if entry.get("lifted") else "")
    if key not in clips:
        raise ValueError(f"No packed source passage for {key}")
    _, count, ticks = clips[key]
    start = entry.get("from", 0)
    end = entry.get("to", ticks - 1)
    first = start // step
    last = min(end // step, count - 1 - int(bool(entry.get("loop"))))
    if first < 0 or first > last or last * step >= ticks:
        raise ValueError(f"Bad source span for {key} {first}-{last} / {count}, {ticks}")
    rows = uses.get(stem.lower(), [])
    def distinct(field):
        return " | ".join(sorted(set(row[field] for row in rows if row[field])))

    record.update(clip=stem, requested_start=start, requested_end=end,
                  lifted=bool(entry.get("lifted")), backwards=bool(entry.get("back")),
                  clip_ticks=ticks, source_first=first * step, source_last=last * step,
                  source_span_ms=round((last - first) * step * 1000 / 60, 3),
                  source_duration_ms=round((ticks - 1) * 1000 / 60, 3),
                  original_base_speeds=distinct("speed"), sequences=distinct("sequence"), paths=distinct("path"))
    return record


def audit(base, pack, references):
    stock = ja.read_animations(base.text(ja.HUMANOID + "animation.cfg"))
    events = audit_md.event_table(base.text(ja.HUMANOID + "animevents.cfg").encode("latin1"))
    uses = defaultdict(list)
    with references.open(encoding="utf-8-sig", newline="") as f:
        for record in csv.DictReader(f):
            uses[record["clip"].lower()].append(record)
    result = []
    directories = [n for n in pack.namelist() if re.fullmatch(
        "models/players/_humanoid_rots_[a-z0-9_]+/animation.cfg", n)]
    for cfg in sorted(directories):
        directory = cfg.rsplit("/", 1)[0] + "/"
        group = directory.split("/")[-2].removeprefix("_humanoid_rots_")
        plan = ja.MOVES["sets"][group]["moves"]
        info = json.loads(pack.read(directory + "rots_source.json"))
        if info["made"]["command"] != "ja":
            raise ValueError("This archive is not a converted JA set")
        text = pack.read(cfg).decode("latin1")
        old, parts = ja.read_animations(text), model_parts(text)
        flags, joined = motions(pack.read(directory + "rootmotion.cfg").decode("latin1"))
        clips, step = clip_lengths(pack.read(directory + "clips.txt").decode("latin1"))
        embedded = audit_md.event_table(pack.read(directory + "animevents.cfg"))
        for key in sorted(set(old) | set(stock)):
            span = stock.get(key)
            shown = old.get(key)
            style, family = audit_md.describe(key)
            normal = family in FAMILIES and span and span[3] and span[1] > 0
            timer = ja_review.timing(span, key, int(key[6])) if normal else ""
            trial = source_fields(plan.get(key), clips, step, uses)
            if trial["clip"] and parts.get(key) != "mapped":
                raise ValueError(f"{group} has no matching installed mapping for {key}")
            paced = bool(normal and joined and shown and shown[1] > 1 and shown[2] == -1 and shown[3] > 0)
            rate = round(1000 * (shown[1] - 1) / timer, 3) if paced else ""
            binding = parts.get(key, "missing" if not shown else "extension")
            treatment = ("restore JA" if key in restore_specials.SPECIAL | restore_specials.READY else
                         "retained in existing pack")
            row = dict(set=group, slot=key, style=style, family=family, origin=binding,
                       overlay_policy=treatment, ja_timer_ms=timer, joined=joined,
                       uses_joined_clock=paced, joined_frame_rate=rate,
                       ordinary_ja_with_track=bool(normal and flags.get(key)),
                       physics_tag="physics" in flags.get(key, "").split(), root_track=flags.get(key, ""),
                       ja_events=len(events[key]), installed_events=len(embedded[key]),
                       same_event_lines=events[key] == embedded[key])
            row.update(fields("ja_", span))
            row.update(fields("installed_", shown))
            row.update(trial)
            result.append(row)
    if not result:
        raise ValueError("No matching JA sets in pack")
    return result

def proposals(catalog):
    # Never infer the time warp from the source clip's total duration.
    # A proposal uses a bounded segment with recorded key phases.
    rows, phases = [], []
    for panel in catalog["slots"]:
        key, times = panel["id"], panel["times"]
        _, start, _, finish, _ = panel["plan"]["flow"]
        for c in panel["candidates"]:
            ticks = c["ticks"]
            if len(ticks) != panel["stock"][1] or c["targetMs"] != times[key]:
                raise ValueError(f"{key} does not fit its stock timing")
            delta = [b - a for a, b in zip(ticks, ticks[1:])]
            if min(delta) <= 0 or ticks[0] != c["first"] or ticks[-1] != c["last"]:
                raise ValueError(f"Non-monotone source timing in {c['id']}")
            average = (ticks[-1] - ticks[0]) / (len(ticks) - 1)
            row = dict(slot=key, source=c["source"], role=c["role"], eligible=c["eligible"],
                       character=c["character"], id=c["id"], style=panel["code"],
                       first=c["first"], last=c["last"], raw_passage_ms=c["sourceMs"],
                       raw_full_ms=c["fullMs"], original_travel=c["rootRemoved"],
                       installed_source=panel["current"]["source"],
                       installed_nominal_ms=nominal(panel["current"]["span"]),
                       ja_nominal_ms=nominal(panel["stock"]), start=start, start_ms=times[start],
                       cut_ms=times[key], normalized_cut_ms=c["targetMs"], finish=finish, finish_ms=times[finish],
                       total_ms=times[start] + times[key] + times[finish],
                       source_per_target=c["rate"], least_step=round(min(delta) / average, 5),
                       greatest_step=round(max(delta) / average, 5),
                       locomotion="stock JA", path=c["path"], sha256=c["sha256"])
            rows.append(row)
            for i, t in enumerate(ticks):
                f = i / (len(ticks) - 1)
                phases.append(dict(id=c["id"], slot=key, key=i, phase=round(f, 6), source_tick=t,
                                   source_since_first_ms=round((t - ticks[0]) * 1000 / 60, 3),
                                   normalized_ms=round(f * times[key], 3),
                                   from_start_ms=round(times[start] + f * times[key], 3)))
    return rows, phases


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("base", "pack", "gameplay", "output"):
        parser.add_argument(arg, type=Path)
    parser.add_argument("--catalog", type=Path)
    args = parser.parse_args()
    args.output.mkdir(exist_ok=True, parents=True)
    base = ja.JaBase(str(args.base))
    try:
        with zipfile.ZipFile(args.pack) as pack:
            rows = audit(base, pack, args.gameplay)
    finally:
        base.close()
    inventory.write_csv(args.output / "installed-timing.csv", rows)
    print("Sets", len(set(r["set"] for r in rows)), "slots", len(rows), dict(Counter(r["origin"] for r in rows)))
    if args.catalog:
        review = json.loads(args.catalog.read_text(encoding="utf-8-sig"))
        summary, phases = proposals(review)
        inventory.write_csv(args.output / "proposed-timing.csv", summary)
        inventory.write_csv(args.output / "source-ticks.csv", phases)
        print(len(summary), "proposals and studies,", len(phases), "keys")


if __name__ == "__main__":
    main()
