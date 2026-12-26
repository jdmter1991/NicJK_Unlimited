"""Package the measured inventory and MD comparison as a searchable local page.

Use after inventory.py --runs ... and audit_md.py. No server, web downloads or game files
are needed once the page has been written. The CSV files are the authoritative tables.
"""
from pathlib import Path
from collections import Counter
import argparse
import csv
import json


def table(path):
    with path.open(encoding="utf-8-sig", newline="") as file:
        data = csv.reader(file)
        fields = next(data)
        rows = list(data)
    if not fields or any(len(row) != len(fields) for row in rows):
        raise ValueError(f"{path} has incomplete rows")
    return dict(fields=fields, rows=rows)


def build(library, md, out):
    clips = table(library / "clips.csv")
    uses = table(library / "gameplay.csv")
    chains = table(library / "chains.csv")
    comparison = table(md / "comparison.csv")
    sets = json.loads((md / "sets.json").read_text(encoding="utf-8-sig"))
    coverage = json.loads((library / "coverage.json").read_text(encoding="utf-8-sig"))
    paths = {r[clips["fields"].index("path")] for r in clips["rows"]}
    linked = [r[uses["fields"].index("path")] for r in uses["rows"]]
    if (len(paths) != coverage["files"] or any(p and p not in paths for p in linked) or
            len(linked) != coverage["slot_refs"] or len(chains["rows"]) != coverage["edges"]):
        raise ValueError("Inventory versions do not match")
    stats = Counter(r[comparison["fields"].index("status")] for r in comparison["rows"])
    dataset = dict(clips=clips, uses=uses, chains=chains, md=comparison)
    material = dict(data=dataset, totals=coverage, md=stats,
                    sets=[{k: row[k] for k in ("set","file","models","bones","frames","compatible","sha256")}
                          for row in sets])
    assets = Path(__file__).with_name("web")
    template = (assets / "catalog.html").read_text(encoding="utf-8")
    bundle = json.dumps(material, ensure_ascii=False, separators=(",", ":"), allow_nan=False)
    page = template.replace("/*DATA*/null", bundle.replace("<", "\\u003c"))
    if out.exists():
        raise FileExistsError(out)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(page, encoding="utf-8")
    print(f"{out.name} · {len(paths)} motions, {len(linked)} slots, {len(comparison['rows'])} comparison rows")


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("library", type=Path)
    cli.add_argument("md", type=Path)
    cli.add_argument("output", type=Path)
    args = cli.parse_args()
    build(args.library, args.md, args.output)
