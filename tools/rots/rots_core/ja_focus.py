"""Prepare a two-style review from a verified catalog and measured server trials."""
import csv
import json
from . import ja_library, ja_review


def restrict(book, trace, trials, control, primary, alternative):
    if (trace["catalogId"] != book["catalogId"] or
            ja_library.sha(ja_library.as_json({k:v for k,v in book.items() if k != "catalogId"}).encode()) != book["catalogId"]):
        raise ValueError("Catalog or blade traces changed")
    result = json.loads(json.dumps(book))
    result["slots"] = [s for s in result["slots"] if s["style"] in (2, 5)]
    changes = []
    for s in result["slots"]:
        key = s["id"]
        def group(run):
            rows = [r for r in trials if r["test"] == run and r["slot"] == key]
            if len(rows) != 10 or len({r["trial"] for r in rows}) != 10:
                raise ValueError("Incomplete trial grid for " + key)
            if len({(r["dx"], r["dy"], r["guard"]) for r in rows}) != 10:
                raise ValueError("Duplicate target layout")
            return {r["trial"]: r for r in rows}
        pending = [c for c in s["candidates"] if c["eligible"]]
        if not pending:
            continue
        baseline = group(control)
        notes = []
        for i, c in enumerate(pending):
            run = [primary, alternative][i]
            sample = group(run)
            if set(sample) != set(baseline):
                raise ValueError("Different trial IDs")
            seen = set()
            for shot in trace["traces"][key]:
                if c["packedSha256"] in shot["paths"] and "ja" in shot["paths"]:
                    t = str(shot["trial"])
                    if shot["control"] != control or t in seen:
                        raise ValueError("Wrong or repeated control trial")
                    for take, row in (("ja", baseline[t]), (c["packedSha256"], sample[t])):
                        path = shot["paths"][take]
                        if (int(row["damage"]) != path["damage"] or
                                int(row["complete_blades"]) != len(path["points"]) or
                                int(row["ready_ms"]) != path["recovery"]):
                            raise ValueError("Trace does not belong to this trial")
                    seen.add(t)
            expected = {k for k, r in baseline.items() if int(r["complete_blades"]) >= 2 and int(sample[k]["complete_blades"]) >= 2}
            if not seen or seen != expected:
                raise ValueError("Blade records disagree for " + c["source"])
            delta = []
            for t, ref in baseline.items():
                actual = sample[t]
                if any(ref[k] != actual[k] for k in ("dx", "dy", "guard", "target_weapon")):
                    raise ValueError("Different layout for " + t)
                a, b = int(ref["damage"]), int(actual["damage"])
                if bool(a) != bool(b):
                    delta.append(f"#{t} {a}→{b}")
                changes.append(dict(slot=key,source=c["source"],run=run,trial=t,
                    forward=ref["dx"],left=ref["dy"],guard=ref["guard"],
                    stock_damage=a,trial_damage=b,stock_first_ms=ref["first_hit_ms"],
                    trial_first_ms=actual["first_hit_ms"],paired_blade=t in seen,
                    changed_contact=bool(a)!=bool(b)))
            if delta:
                c["eligible"] = False
                c["role"] = "Requires further correction"
            notes.append(c["source"] + (" changed contact in " + ", ".join(delta) if delta else " matched all 10 hit or miss outcomes"))
        usable = [c for c in pending if c["eligible"]]
        if usable:
            best = min(usable, key=lambda c: c["blade"]["tip_rms"])
            for c in usable:
                c["role"] = "Recommended replacement" if c is best else "Alternative replacement"
            s["recommendation"] = "Review " + best["source"]
        else:
            s["recommendation"] = "Keep vanilla · review the differences"
        s["reason"] = s["reason"] + " " + ". ".join(notes) + "."
    result.pop("catalogId")
    result["catalogId"] = ja_library.sha(ja_library.as_json(result).encode())
    return result, changes


def export(source, grid, output, control, primary, alternative):
    def read(name):
        return json.loads((source/name).read_text(encoding="utf-8-sig"))
    trace = read("contacts.json")
    with grid.open(encoding="utf-8-sig", newline="") as stream:
        book, changes = restrict(read("catalog.json"), trace, list(csv.DictReader(stream)), control, primary, alternative)
    output.mkdir(exist_ok=True, parents=True)
    keys = {s["id"] for s in book["slots"]}
    trace = dict(catalogId=book["catalogId"],traces={k:v for k,v in trace["traces"].items() if k in keys})
    for name,value in [("catalog",book),("contacts",trace)]:
        (output/(name+".json")).write_text(ja_library.as_json(value),encoding="utf-8")
    with (output/"trials.csv").open("w",encoding="utf-8-sig",newline="") as stream:
        writer=csv.DictWriter(stream,fieldnames=list(changes[0]))
        writer.writeheader()
        writer.writerows(changes)
    ja_review.save_page(output,book,read("material.json"))
    return book


def main():
    import argparse
    from pathlib import Path
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("review", type=Path)
    parser.add_argument("styles", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("control")
    parser.add_argument("primary")
    parser.add_argument("alternative")
    args = parser.parse_args()
    if args.review.resolve() == args.output.resolve():
        parser.error("Choose a separate output directory for the focused catalog")
    book = export(args.review, args.styles, args.output, args.control, args.primary, args.alternative)
    print(book["catalogId"], len(book["slots"]), "slots")


if __name__ == "__main__":
    main()
