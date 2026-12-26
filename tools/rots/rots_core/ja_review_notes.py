"""Generate review notes and tables from the exact published comparison."""
import argparse
import csv
import json
from pathlib import Path
from urllib.parse import quote

from . import ja_library, ja_review


def table(path, rows):
    with path.open("w", encoding="utf-8-sig", newline="") as file:
        fields = list(dict.fromkeys(k for row in rows for k in row))
        writer = csv.DictWriter(file, fields)
        writer.writeheader()
        writer.writerows(rows)


def describe(s):
    key, old = s["id"], s["current"]
    start, finish = s["plan"]["flow"][1], s["plan"]["flow"][-2]
    first, count, loop, fps = s["stock"]
    base = dict(style=s["code"], slot=key, description=s["direction"], decision=s["status"],
                recommendation=s["recommendation"], why=s["reason"], stock_first=first,
                stock_count=count, stock_loop=loop, stock_fps=fps, stock_ms=s["times"][key],
                nominal_ms=round(count*1000/abs(fps), 3), start=start, start_ms=s["times"][start],
                recovery=finish, recovery_ms=s["times"][finish],
                previous_library=old["directory"], previous=old["source"], previous_first=old["span"][0],
                previous_count=old["span"][1], previous_fps=old["span"][3],
                previous_gla=old["glaSha256"], previous_nominal_ms=old["metadataMs"])
    if not s["candidates"]:
        yield dict(**base, offer="Stock only", eligible=False)
    for i, c in enumerate(s["candidates"]):
        q, b, j, m = c["measurements"], c["blade"], c["joint"], c["mesh"]
        yield dict(**base, offer=i+1, eligible=c["eligible"], role=c["role"], choice_id=c["id"],
                   source=c["source"], owner=c["character"], path=c["path"], sha256=c["sha256"],
                   sequences=c["sequence"], tick_first=c["first"], tick_last=c["last"],
                   passage_ms=c["sourceMs"], full_ms=c["fullMs"], normalized_ms=c["targetMs"],
                   rate=c["rate"], control_ticks=json.dumps(c["ticks"]), spine=c["spine"],
                   aim_fraction=c["guide"][0], wrist_fraction=c["guide"][1],
                   forward_fraction=c.get("forward", 0.), limit_bend=c.get("limit_bend", False),
                   stock_keys_at_each_end=2 if c.get("anchor") else 1, stock_grip=c.get("stock_grip", False),
                   palm_axis_error_deg=j.get("palm_axis_off_deg", ""),
                   first_three_step_error=b.get("first_three_step_error", ""),
                   last_three_step_error=b.get("last_three_step_error", ""),
                   key_change_error=b.get("key_change_error", ""), key_speed_ratio=b.get("key_speed_ratio", ""),
                   minimum_elbow_r=j["right_elbow_min_deg"], minimum_elbow_l=j["left_elbow_min_deg"],
                   source_travel_removed=c["rootRemoved"], source_air=c["air"], support=c["supported"],
                   pelvis_error=q["pelvis_error"], ankle_error=q["ankle_error"], palm_error=q["hand_error"],
                   support_error=q["support_error"], arm_drift=c["sampling"]["joint_arm"],
                   start_delta=j["entry_delta"], end_delta=j["exit_delta"],
                   first_tip_step_angle=j["entry_step_turn_deg"], last_tip_step_angle=j["exit_step_turn_deg"],
                   tip_rms=b["tip_rms"], tip_max=b["tip_worst"], sweep_error=b["degrees_off"],
                   peak_ja=b["reach_ja"], peak_fitted=b["reach_new"], min_lead=b["front_min_lead"],
                   max_lead=b["front_max_lead"], tilt_rms=b["orientation_deg"],
                   body_tests=len(m["models"]), touches=json.dumps(m["hits"], sort_keys=True),
                   grip_crossings=json.dumps(m.get("grip", {}), sort_keys=True),
                   identical_flap_samples=json.dumps(m.get("stock_flap", {}), sort_keys=True),
                   packed_sha256=c["packedSha256"])


def routes(slot):
    for suffix, route in slot["plan"]["choices"].items():
        cuts = [k for k in route if ja_library.SWING.fullmatch(k)]
        angle = slot["plan"].get("angles", {}).get(suffix)
        stop = slot["style"] == 3 and angle is not None and not 135 <= angle <= 215
        if not cuts or cuts[0] != slot["id"] or (route != slot["plan"]["flow"] if stop else
                                                len(cuts) != 2 or not cuts[1].endswith(suffix)):
            raise ValueError(f"Bad route for {slot['id']}")
        segment = route[1:-1]
        yield dict(style=slot["code"], first=cuts[0], requested=f"BOTH_A{slot['style']}_{suffix}",
                   angle=angle, next="" if stop else cuts[1],
                   bridge="Return to ready" if stop else next((k for k in route if k.startswith("BOTH_T")), "Direct"),
                   start=segment[0], finish=segment[-1], sequence=" → ".join(route),
                   timer_ms=" + ".join(str(slot["times"][k]) for k in segment),
                   total_ms=sum(slot["times"][k] for k in segment))


def short(c):
    tick = f"{c['first']}–{c['last']}"
    tag = "" if c["eligible"] else " (study only)"
    return f"`{c['source']}` {tick}{tag}"


def actions(catalog):
    count = sum(bool(c["eligible"]) for s in catalog["slots"] for c in s["candidates"])
    return [
        "# Choosing the JA saber cuts",
        "",
        "**No artistic choices are approved in this review.** Start in [Saber review](Saber%20review.html). "
        "Yellow comes first. The second tab is Tavion. Compare the full approach and return before judging a still frame.",
        "",
        "1. Play the original speed first. Slow down and use the forward and back controls to inspect the two poses on each side of contact.",
        ("2. The trail starts from Kyle’s stock single_1 emitter and follows the tip of its 40-unit blade. "
         "Check reach from the side and direction from the front." if catalog.get("saber") else
         "2. The trail follows a 40-unit blade from Kyle’s hand. Check reach from the side and direction from the front."),
        "3. Play the full chain. Change the next cut to test the exit. A chain can use your saved choice for the second cut.",
        "4. Select a take, keep JA or request a correction. Rejecting one take leaves the others open. A note can pinpoint a problem such as the wrist turning at the exit.",
        "5. Export the decisions JSON. The local browser copy is convenient but can disappear when a file moves or browser data is cleared. Import the export to resume this exact review.",
        "",
        f"This comparison contains {len(catalog['slots'])} original slots and {count} selectable passages. "
        "All have a vanilla option. Previous replacements are shown as examples from specific installed packs. "
        "The model and server configuration determine which pack a player actually sees.",
        "",
        "**Reading the tables**",
        "",
        "Ranges on the proposed takes are inclusive 60 Hz source ticks. Attack times use the stock JA timer for the move before gameplay modifiers. "
        "The full original source clip may be much longer. Only the chosen phrase is fitted to the JA interval. "
        "Recommended means I favor trying that take. Alternative means JA remains a good choice. Keep vanilla and Requires further correction leave the current study unavailable. "
        "The UI preserves your selection separately from every recommendation.",
        "",
    ]

def notes(catalog):
    lines = actions(catalog)
    for style in (2, 5, 1, 3, 4):
        rows = [r for r in catalog["slots"] if r["style"] == style]
        if len(rows) != 7:
            raise ValueError(f"Missing slots for style {style}")
        lines.extend([f"## {rows[0]['name']} · {rows[0]['code']}", "",
                      "| Stock motion and time | Previous source | First study | Second study | Recommendation |",
                      "|---|---|---|---|---|"])
        for s in rows:
            key = s["id"]
            old = s["current"]
            offers = [short(c) for c in s["candidates"]] + ["—", "—"]
            link = "[`" + key + "`](Saber%20review.html#" + quote(key) + ")"
            lines.append(f"| {link} · {s['times'][key]} ms | `{old['source']}` | {offers[0]} | {offers[1]} | {s['recommendation']} |")
        lines.append("")
        for s in rows:
            lines.append(f"* **{s['direction']}**. {s['reason']}")
        lines.append("")
        if style == 2:
            lines.extend(["### Yellow starts, transitions and recoveries", "",
                          "Keep the seven JA starts and seven JA returns. Each trial preserves the exact first and last packed frames of the cut and uses the original legs. "
                          "An exact seam pose can still hide a sharp change in speed or direction. Inspect the two rising cuts as they lead into another overhead. "
                          "The upper-left descent is a useful check on the change from one hand to two.",
                          "",
                          "The 49 ordered yellow follow-ups use six direct links and 43 bridge routes. "
                          "The bottom endpoint uses JA’s alternate link rules. For a fresh Strong cut the preview returns to stance "
                          "when the requested angle is outside the JA range of 135 to 215 degrees. "
                          "The game still decides which chains can start from the current input and combat state. "
                          "See `chains.csv` for every bridge and timer.", ""])
        if style == 5:
            lines.extend(["### Yoda specials", "",
                          "Keep `BOTH_A1_SPECIAL_YODA` on its NicJK alias to `BOTH_A1_SPECIAL` for this pass. "
                          "The full Yoda spin in `yoda_atk_so1` rises about 61.5 units and travels about 143. "
                          "The stock timing and movement cannot represent that flight reliably. "
                          "Keep `BOTH_FORCELEAP2_T__B_` on the JA leap. The full `yoda_atk_so2` conflicts with the original impulse. "
                          "The native fighter keeps the complete airborne performances.",
                          "",
                          "The two horizontal studies use the interval before lift-off or after landing. "
                          "They borrow a gesture from a longer action. They do not inherit its active damage ticks or motion over the floor.", ""])
    lines.extend(["## Dual and staff", "",
                  "Retain the original attacks, transitions and specials. The single-blade studies do not establish valid off-hand or rear-blade timing. "
                  "Use the live gameplay captures to judge the jumping and lateral attacks.", "",
                  "## What the measurements mean", "",
                  "The viewer uses the existing scene code and sampled Ghoul2 poses. It shows a common JA clock, camera, model, ground and blade. "
                  "The two legacy columns in the data tables distinguish the source file rate from the gameplay timer. "
                  "The viewer does not simulate opponent collision, movement across a map, blending from arbitrary inputs or the server’s damage decision. "
                  "Live trials are separate evidence.",
                  "",
                  "`proposals.csv` contains source file hashes, full and trimmed durations, control ticks, grip errors, "
                  "start and end offsets, wrist and blade measurements, mesh results and the exact selection identifier. "
                  "The blade check is limited to the sampled poses on six bodies. A clear path here is only one part of combat testing.",
                  "",
                  f"Conversion version `{catalog['version']}`  ",
                  f"Review identifier `{catalog['catalogId']}`", ""])
    return "\n".join(lines)


def read_rows(folder, stem):
    with (folder / (stem + ".csv")).open(encoding="utf-8-sig", newline="") as file:
        return list(csv.DictReader(file))


def native_profiles(book, timing):
    """Cross-reference diagnostic script runs without touching the decision ID."""
    requests = {(r["actor"], r["sequence"]): r for r in read_rows(timing, "sequence-times")}
    options = {c["id"]: (p["id"], c) for p in book["slots"] for c in p["candidates"]}
    clock = {r["id"]: r for r in read_rows(timing, "proposed-timing")}
    if set(clock) != set(options):
        raise ValueError("Timeline and candidates differ")
    profiles = {}
    for key, (slot, c) in options.items():
        ref = clock[key]
        if (ref["slot"] != slot or c["sha256"] != ref["sha256"] or
                int(ref["normalized_cut_ms"]) != c["targetMs"]):
            raise ValueError("Stale timing for " + slot)
        profiles[key] = dict(minStep=float(ref["least_step"]), maxStep=float(ref["greatest_step"]),
                             scripts=[])
    for window in read_rows(timing, "source-windows"):
        key = window["candidate"]
        slot, c = options[key]
        actor, seq = window["actor"], window["sequence"]
        src = requests[actor, seq]
        if (window["requested_slot"] != slot or c["source"] != window["source"] or
                src["path"].casefold() != c["path"].casefold() or int(window["cut_ms"]) != c["targetMs"] or
                int(window["first"]) != c["first"] or int(window["last"]) != c["last"]):
            raise ValueError("Stale script reference for " + slot)
        samples, active, air = (int(window[k]) for k in ("samples", "blade_ticks", "airborne"))
        if min(samples, air, active) < 0 or max(air, active) > samples:
            raise ValueError("Invalid tick counts for " + key)
        profiles[key]["scripts"].append(dict(
            actor=actor, sequence=seq, samples=samples, active=active, air=air,
            duration=float(src["entry_to_exit_ms"]) if src["entry_to_exit_ms"] else None,
            travel=float(src["net_travel"]), recovery=float(src["blades_recovery_ms"])
            if src["blades_recovery_ms"] else None, windows=json.loads(src["blades_ticks_frames"])))
    return profiles


def annotate(path, book, timing):
    data = json.loads((path / "material.json").read_text(encoding="utf-8"))
    data["nativeProfiles"] = native_profiles(book, timing)
    ja_review.save_page(path, book, data)


def checked_routes(slots):
    """Cover every requested direction, including returns that refuse a chain."""
    expected = {(f"BOTH_A{style}_{first}", f"BOTH_A{style}_{second}")
                for style in ja_review.STYLES for first in ja_review.DIRECTIONS
                for second in ja_review.DIRECTIONS}
    result = []
    for slot in slots:
        if "angles" in slot["plan"]:
            plan = ja_review.paths(slot["style"], slot["id"][8:])
            if any(slot["plan"][k] != plan[k] for k in ("angles", "choices", "flow")):
                raise ValueError(f"Unexpected follow-up plan for {slot['id']}")
        for row in routes(slot):
            key = row["first"], row["requested"]
            if key not in expected:
                raise ValueError(f"Unexpected or repeated transition {key}")
            expected.remove(key)
            result.append(row)
    if expected:
        raise ValueError("Missing transition requests")
    return result


def export(path, timing=None):
    book = json.loads((path / "catalog.json").read_text(encoding="utf-8-sig"))
    content = {k: v for k, v in book.items() if k != "catalogId"}
    if book["catalogId"] != ja_library.sha(ja_library.as_json(content).encode()):
        raise ValueError("The reviewed catalog has changed")
    proposals = [r for s in book["slots"] for r in describe(s)]
    transitions = checked_routes(book["slots"])
    if not all(r["decision"] == ja_review.PENDING for r in proposals):
        raise ValueError("Expected the undecided reference catalog")
    table(path / "proposals.csv", proposals)
    table(path / "chains.csv", transitions)
    (path / "Choosing the cuts.md").write_text(notes(book), encoding="utf-8")
    if timing:
        annotate(path, book, timing)
    print(len(proposals), "proposal rows and", len(transitions), "chain routes")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--timing", type=Path, help="include the compiled script measurements in the offline preview")
    args = parser.parse_args()
    export(args.folder, args.timing)
