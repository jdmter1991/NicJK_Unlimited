"""Generate an offline pose and timing viewer from audit_md's installed-set comparison."""
import argparse
import csv
import hashlib
import json
from pathlib import Path
import zipfile

import numpy as np

from . import ghoul2, ja
from .audit_md import frames, valid
from .ja_review import motion, stock_model, save_page


def build(base, pack, folder):
    humanoid = base.humanoid()
    body, pictures = stock_model(base, humanoid)
    model = ghoul2.ModelFile(base.read("models/players/kyle/model.glm"))
    still = np.repeat(np.eye(3, 4)[None], len(humanoid.names), 0)
    hilts = {hand: ghoul2.bolt_matrix(next(s.lods[0] for s in model.surfaces if s.name == f"*{hand}_hand"), still)
             for hand in ("l", "r")}
    original = ja.read_animations(base.text(ja.HUMANOID + "animation.cfg"))
    clips, pairs, stock = {}, [], {}
    sets = {row["set"]: row for row in json.loads((folder / "sets.json").read_text(encoding="utf-8-sig"))}
    with (folder / "comparison.csv").open(newline="", encoding="utf-8-sig") as src:
        for row in csv.DictReader(src):
            if row["status"] in ("Different poses", "Near stock, timing change"):
                pairs.append(row)

    def store(skel, key, spec, density):
        if not valid(spec, skel):
            raise ValueError(f"{key} is missing, invalid or has no timing")
        keys = frames(spec)
        if len(keys) == 1:
            poses = np.repeat(skel.final(keys), 2, axis=0)
        elif density > 1:
            ticks = np.linspace(keys[0], keys[-1], 1 + density * (len(keys) - 1))
            poses = ghoul2.sampled_pose(skel, ticks)
        else:
            poses = skel.final(keys)
        # Keep unique packed poses once. Family, timing and identifiers are on the row.
        digest = hashlib.sha256(poses.astype("<f4").tobytes()).hexdigest()[:32]
        if digest not in clips:
            clips[digest] = motion("pose", humanoid, hilts, poses, 1000, left=True)
        return digest

    with zipfile.ZipFile(pack) as archive:
        names = {path.lower(): path for path in archive.namelist()}
        for name in sorted({record["set"] for record in pairs}):
            meta = sets[name]
            path = meta["file"].lower()
            data = archive.read(names[path])
            if hashlib.sha256(data).hexdigest() != meta["sha256"]:
                raise ValueError(f"{name} has changed since audit")
            custom = ghoul2.SkeletonFile.read(data)
            if custom.names != humanoid.file.names or custom.parents != humanoid.file.parents:
                raise ValueError(f"{name} does not share the JA joint hierarchy")
            cfg = ja.read_animations(archive.read(names[path.rsplit("/", 1)[0] + "/animation.cfg"]).decode("latin1"))
            for entry in pairs:
                if entry["set"] != name:
                    continue
                key = entry["set_id"]
                density = 4 if entry["family"] in ("Directional attack", "Special", "Start", "Transition", "Return", "Stance change") else 1
                entry["density"] = density
                if key not in stock:
                    stock[key] = store(humanoid.file, key, original[key], density)
                entry["first"] = stock[key]
                entry["second"] = store(custom, key, cfg[key], density)
    order = ["Directional attack", "Special", "Start", "Transition", "Return", "Bounce", "Deflection",
             "Stance change", "Stance / saber", "Locomotion", "Force", "Other"]
    pairs.sort(key=lambda r: (order.index(r["family"]) if r["family"] in order else len(order),
                              r["style"] != "Tavion", r["set"], r["set_id"]))
    print(f"{len(pairs)} comparisons, {len(clips)} unique pose streams", flush=True)
    return dict(pairs=pairs), dict(clips=clips, body=body, pictures=pictures)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("base", "pack", "folder"):
        parser.add_argument(name, type=Path)
    args = parser.parse_args()
    base = ja.JaBase(str(args.base))
    try:
        catalog, material = build(base, args.pack, args.folder)
        save_page(args.folder, catalog, material, tool="md", name="MD comparison.html")
    finally:
        base.close()


if __name__ == "__main__":
    main()
