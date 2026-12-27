"""Translate JA_AnimForge proposals into separate per-moveset review plans.

No conversion, installation or approval is implied by a pick.
"""
import argparse
import json
import math
from pathlib import Path
from . import ja
from .ja_library import sha, as_json


def plans(files, destinations, slots, sources):
    known = {s["name"]: s for s in slots}
    clips = {s["path"]: s for s in sources}
    if len(known) != len(slots) or len(clips) != len(sources):
        raise ValueError("Duplicate reference entry")
    groups = {}
    if files.get("version") != 1 or files.get("stage") != "proposals":
        raise ValueError("Expected a JA_AnimForge proposal")
    for key, choice in files["picks"].items():
        target = choice["target"]
        slot = known[choice["slot"]]
        name = slot["name"]
        if (target not in destinations or key != target + "/" + name or
                choice["fingerprint"] != slot["fingerprint"] or choice["jaMs"] != slot["ms"]):
            raise ValueError("Unrecognized assignment or different JA target")
        kind = choice["kind"]
        plan = dict(slot=name, kind=kind, note=choice["note"], reference_ms=slot["ms"])
        if kind == "full":
            source = clips[choice["path"]]
            if (source["sha256"] != choice["sha256"] or choice["source"] != source["clip"] or
                    choice["first"] != 0 or choice["last"] != source["frames"] - 1):
                raise ValueError("Full source missing or clipped")
            raw = max(1/60, source["seconds"]) * 1000
            timing = {"raw": raw, "ja": slot["ms"], "flow": sum(x["ms"] for x in slot.get("flow", [slot]))}
            multiplier = choice["adjust"]
            if type(multiplier) not in (int, float) or not .05 <= multiplier <= 4:
                raise ValueError("Invalid manual speed")
            duration = timing[choice["mode"]] / multiplier
            if (not math.isclose(duration, choice["durationMs"], abs_tol=.001) or
                    not math.isclose(raw / duration, choice["rate"], abs_tol=1e-8)):
                raise ValueError("Inconsistent source timing")
            plan.update(path=source["path"], sha256=source["sha256"], first=0, last=choice["last"],
                        timing=choice["mode"], speed=raw / duration, duration_ms=duration,
                        paired=source["paired"], source_binding=source.get("actor") or source["family"])
            edit = choice.get("mirror","none")
            if edit not in ("none","full","legs"):
                raise ValueError("Invalid mirror edit")
            plan["mirror"] = edit
            if "parts" in source:
                plan.update(recording=source["recording"], steps=source["parts"], moves=source["moves"])
        elif kind == "fitted":
            hits = [c for c in slot["picks"] if c["id"] == choice["id"] and
                    c["sha"] == choice["packedSha256"] and c["path"] == choice["path"] and
                    c["source"] == choice["source"] and c["first"] == choice["first"] and
                    c["last"] == choice["last"] and choice["durationMs"] == slot["ms"]]
            if len(hits) != 1:
                raise ValueError("Unknown fitted passage")
            plan.update(take=hits[0], timing="excerpt", duration_ms=slot["ms"])
        elif kind != "stock":
            raise ValueError("Unknown choice")
        groups.setdefault(target, []).append(plan)
    return {key:dict(target=key, stage="proposals", choices=items) for key,items in groups.items()}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("library", "decisions", "output"):
        parser.add_argument(name, type=Path)
    args = parser.parse_args()
    def read(path):
        return json.loads(path.read_text(encoding="utf-8-sig"))
    slots = read(args.library/"slots.json")
    for slot in slots:
        slot["fingerprint"] = sha((args.library/"ForgeData"/(slot["key"] + ".js")).read_bytes())
    destinations = ["rots_humanoid_" + ("obiwan" if s == "obi" else s) for s in ja.MOVES["sets"]]
    destinations.append("nicjk_humanoid")
    sources = read(args.library/"originals.json")
    if (args.library/"combos.json").is_file():
        replays = read(args.library/"combos.json")
        hashes = {s["path"]:s["sha256"] for s in sources}
        for replay in replays:
            if any(hashes.get(p["path"]) != p["sha256"] for p in replay["parts"]):
                raise ValueError("Replay source changed")
        sources.extend(replays)
    result = plans(read(args.decisions), destinations, slots, sources)
    args.output.mkdir(exist_ok=True, parents=True)
    for target, plan in result.items():
        (args.output/(target + ".json")).write_text(as_json(plan), encoding="utf-8")
        print(target, len(plan["choices"]))


if __name__ == "__main__":
    main()
