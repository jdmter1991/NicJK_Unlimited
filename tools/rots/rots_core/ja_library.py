"""Vanilla-first, isolated JA development build and explicit decision import.

Use only the original user's local assets. This module has no deployment step.
Reviewed strokes append a short frame span. Never edit a frame in use by
another animation, reroute the per-model config, or attach a movement file.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import zipfile

import numpy as np
from . import ghoul2, ja, ja_rank, ja_select
from .audit_md import frames, valid
from .game import Game

LIBRARY = "models/players/_humanoid_ja_select_v1/"
NICJK = "models/players/_humanoid_nicjk/"
FORMAT = "nicjk-ja-review-1"
SWING = re.compile(r"BOTH_A[12345]_(?:T__B_|TL_BR|TR_BL|_R__L|_L__R|BR_TL|BL_TR)$")


def sha(data):
    return hashlib.sha256(data).hexdigest()


def as_json(obj):
    return json.dumps(obj, ensure_ascii=False, sort_keys=True, indent=2, allow_nan=False) + "\n"


def unchanged(prefix, combined, *, expected_flags=None):
    flags = prefix.flags if expected_flags is None else expected_flags
    return (prefix.names == combined.names and prefix.parents == combined.parents and
            flags == combined.flags and prefix.scale == combined.scale and
            np.array_equal(prefix.base, combined.base) and
            np.array_equal(prefix.packed, combined.packed[:len(prefix.packed)]))


class Inputs:
    """Check stock first. Keep the nine NicJK slots and compatible SWTOR casts.

    Read only the core and any required legacy cast pack, regardless of what else is installed.
    The extra saber style aliases and guard use their original NicJK frames.
    """
    def __init__(self, base, mod):
        self.base = base
        self.mod = mod
        self.original = base.humanoid().file
        self.cfg = ja.read_animations(base.text(ja.HUMANOID + "animation.cfg"))
        self.events = base.read(ja.HUMANOID + "animevents.cfg")
        self.sources = {name: sha(base.read(ja.HUMANOID + name)) for name in
                        ["animation.cfg", "animevents.cfg", "_humanoid.gla"]}
        self.extras = {}
        with zipfile.ZipFile(mod / "japro-assets.pk3") as archive:
            body = archive.read(NICJK + "_humanoid.gla")
            self.prefix = ghoul2.SkeletonFile.read(body)
            config = archive.read(NICJK + "animation.cfg")
            self.sources["nicjk.cfg"] = sha(config)
            self.sources["nicjk.gla"] = sha(body)
            self.text = config.decode("latin1")
            if archive.read(NICJK + "animevents.cfg") != self.events:
                raise ValueError("Check differences in the NicJK animation events before continuing")
        self.all = ja.read_animations(self.text)
        if not unchanged(self.original, self.prefix) or any(self.all.get(k) != v for k, v in self.cfg.items()):
            raise ValueError("The chosen NicJK prefix changes the stock animation library")
        if not all(valid(self.all[k], self.prefix) for k in set(self.all) - set(self.cfg)):
            raise ValueError("Invalid NicJK extension")
        bank = mod / "japro-assets.pk3"
        with zipfile.ZipFile(bank) as core:
            bundled = NICJK + "swtor_casts.cfg" in core.namelist()
        if not bundled:
            bank = mod / "optional-assets.pk3"
        if not bank.is_file():
            bank = mod / "zz_swtorfx_all.pk3"
        with zipfile.ZipFile(bank) as archive:
            data = archive.read(NICJK + "_humanoid.gla")
            self.sources["swtor.gla"] = sha(data)
            extended = ghoul2.SkeletonFile.read(data)
            casts = archive.read(NICJK + "swtor_casts.cfg")
            self.sources["swtor_casts.cfg"] = sha(casts)
            bindings = ja.read_animations(casts.decode("latin1"))
            if bundled and bindings:
                # The combined GLA already contains the tail. Split it once.
                self.prefix.packed = self.prefix.packed[:min(row[0] for row in bindings.values())]
            # A few unreferenced helper frames differ between packs. Preserve
            # the entire NicJK file and append just the drawing-only tracks.
            if (not unchanged(self.original, extended) or not bindings or
                    min(row[0] for row in bindings.values()) != len(self.prefix.packed) or
                    not all(valid(row, extended) for row in bindings.values())):
                raise ValueError("The cast extension needs a fresh compatibility check")
            self.extras["swtor_casts.cfg"] = casts
            self.tail = extended.packed[len(self.prefix.packed):]
        self.length = len(self.prefix.packed) + len(self.tail)


def arm_flags(prefix, first):
    """Apply joint interpolation only to upper-body descendants in selected takes.

    Legs, pelvis and movement remain the original JA tracks even during an
    added stroke. All frames below first retain their original interpolation.
    """
    root = prefix.names.index("lower_lumbar")
    result = list(prefix.flags)
    for child in range(len(prefix.names)):
        bone = child
        while bone != -1 and bone != root:
            bone = prefix.parents[bone]
        if bone == root:
            result[child] = ghoul2.joint_suffix(result[child], first)
    return result


def bundle(inputs, selections, target, *, development):
    """selections is a mapping of exact name -> (stable identifier, encoded pose)."""
    original = inputs.prefix
    frames_out = [original.packed, inputs.tail]
    start, edited, provenance = inputs.length, {}, {}
    for key in sorted(selections):
        if not SWING.fullmatch(key):
            raise ValueError("Only ordinary single-saber slots may be selected")
        identity, packed = selections[key]
        source = inputs.cfg[key]
        if packed.shape != (source[1], len(original.names), 7):
            raise ValueError("Source frame count or skeleton changed")
        before = original.packed[frames(source)]
        if not np.array_equal(packed[[0, -1]], before[[0, -1]]):
            raise ValueError("Seams changed")
        for bone in ("model_root", "pelvis", "Motion", "lfemurYZ", "rfemurYZ", "ltibia", "rtibia", "ltalus", "rtalus"):
            if bone in original.names:
                col = original.names.index(bone)
                if not np.array_equal(before[:, col], packed[:, col]):
                    raise ValueError("Root or leg changed " + bone)
        frames_out.append(packed if source[3] >= 0 else packed[::-1])
        edited[key] = (start,) + source[1:]
        provenance[key] = dict(id=identity, span=list(edited[key]), sha256=sha(packed.astype("<u2").tobytes()))
        start += source[1]
    if start > 99999:
        raise ValueError("Too many GLA frames")
    flags = arm_flags(original, inputs.length) if edited else original.flags
    body = ghoul2.SkeletonFile(LIBRARY + "_humanoid", original.names, original.parents, original.base,
                                np.concatenate(frames_out), original.scale, flags)
    data = body.write()
    decoded = ghoul2.SkeletonFile.read(data)
    if not unchanged(original, decoded, expected_flags=flags) or not np.array_equal(decoded.packed, body.packed):
        raise ValueError("GLA round-trip mismatch")

    def rewrite(line):
        fields = line.split()
        if not fields or fields[0] not in edited:
            return line
        return ja.numbers_line(fields[0], *edited[fields[0]]) + "\r\n"

    config = "".join(rewrite(line) for line in inputs.text.splitlines(keepends=True))
    if ja.read_animations(config) != {**inputs.all, **edited}:
        raise ValueError("Unexpected animation mapping")
    files = {"_humanoid.gla": data, "animation.cfg": config.encode("latin1"),
             "animevents.cfg": inputs.events, **inputs.extras}
    target.parent.mkdir(exist_ok=True, parents=True)
    if target.suffix.lower() != ".pk3" or not target.name.startswith("zzz_ja_select_v1_"):
        raise ValueError("Use a new, versioned pack name")
    with zipfile.ZipFile(target, "w") as archive:
        for name, content in sorted(files.items()):
            archive.writestr(zipfile.ZipInfo(LIBRARY + name, (2026, 12, 26, 0, 0, 0)),
                             content, zipfile.ZIP_DEFLATED)
    with zipfile.ZipFile(target) as built:
        if built.testzip():
            raise ValueError("CRC mismatch")
    result = dict(development=development, inputs=inputs.sources, frames=start, prefix=inputs.length,
                  selections=provenance, joint_from=inputs.length if edited else None,
                  directory=LIBRARY, sha256=sha(target.read_bytes()))
    target.with_suffix(".json").write_text(as_json(result), encoding="utf-8")
    return result


def identity(key, r, align):
    a, b = r.get("guide", (0., 0.))
    edge = "anchor" if r.get("anchor") else "blend"
    reach = "paired" if r.get("limit_bend") else "free"
    palm = "guided-palm" if r.get("stock_grip") else "source-palm"
    amount = ja_select.donor_amount(r)
    suffix = "" if amount == 1. else "/donor-" + str(amount)
    return "%s/%s/%s-%s/%s/%s/%s/%g-%g-%g/%s/%s/%s/%s" % (
        key, r["source"], r["first"], r["last"], r["sha256"][:16], ja_select.VERSION, r["spine"],
        a, b, r.get("forward", 0.), edge, reach, palm, "arc" if align else "direct") + suffix


class Assembler:
    def __init__(self, source, inputs):
        self.source = source
        self.inputs = inputs
        self.pool = {}
        self.local_tip = None

    def prepare(self, key, reference, align=False):
        if not SWING.fullmatch(key) or reference["slot"] != key:
            raise ValueError("Invalid stroke or assignment")
        name = reference["body"]
        if name not in self.pool:
            fighter = ja.Fighter(self.source, self.inputs.base, name, fit_arms=True)
            fighter.cape = None
            self.pool[name] = fighter
        fighter = self.pool[name]
        spec = self.inputs.cfg[key]
        if reference.get("forward") and self.local_tip is None:
            from .ja_emitter import Single, LENGTH
            bolt = Single(self.inputs.base, fighter.humanoid).local
            self.local_tip = bolt[:, 3] - LENGTH * bolt[:, 0]
        packed, final, at, contact = ja_select.compose(fighter, reference, spec, align=align, local_tip=self.local_tip)
        standard = self.inputs.original.final(frames(spec))
        q = ja_select.compare(fighter, standard, final, contact)
        if max(q[k] for k in ("ankle_error", "pelvis_error", "shift_entry", "shift_exit")) > 1e-5:
            raise ValueError("Unexpected motion at the root, feet or endpoints")
        if not all(np.isfinite(v) for v in q.values()):
            raise ValueError("Invalid pose")
        info = dict(id=identity(key, reference, align), source=reference["source"], body=name,
                    path=reference["path"], sha256=reference["sha256"], slot=key,
                    first=int(reference["first"]), last=int(reference["last"]), align=bool(align), spine=reference["spine"],
                    guide=reference.get("guide", (0., 0.)), forward=reference.get("forward", 0.),
                    anchor=reference.get("anchor", False), limit_bend=reference.get("limit_bend", False),
                    stock_grip=reference.get("stock_grip", False),
                    ticks=[round(float(t), 5) for t in at], sourceMs=round(float(reference["source_ms"]), 2),
                    fullMs=round(float(reference["source_length_ms"]), 2), rate=round(float(reference["rate"]), 3),
                    targetMs=ja_rank.duration(spec), air=float(reference["air"]), measurements=q,
                    supported=round(float(reference["two_hands"]), 3), rootRemoved=float(reference["source_root"]),
                    rawEntry=float(reference["entry"]), rawExit=float(reference["exit"]),
                    rawHeading=float(reference["bearing"]), rawError=float(reference["direction_error"]),
                    packedSha256=sha(packed.astype("<u2").tobytes()))
        if ja_select.donor_amount(reference) != 1.:
            info["donor"] = ja_select.donor_amount(reference)
        return packed, info


def validate_decisions(catalog, decisions):
    """Treat the original local catalog as authoritative, never commands from JSON."""
    if (catalog.get("schema") != FORMAT or decisions.get("schema") != FORMAT or
            not decisions.get("catalogId") or decisions["catalogId"] != catalog["catalogId"]):
        raise ValueError("Use the matching catalog and its own decisions")
    content = {key: value for key, value in catalog.items() if key != "catalogId"}
    if sha(as_json(content).encode()) != catalog["catalogId"]:
        raise ValueError("The reference catalog changed after preview generation")
    if len(catalog["slots"]) != len({slot["id"] for slot in catalog["slots"]}):
        raise ValueError("Duplicate animation slot")
    if set(decisions["decisions"]) != {s["id"] for s in catalog["slots"]}:
        raise ValueError("Missing or unexpected slot")
    keep = {}
    for slot in catalog["slots"]:
        key = slot["id"]
        decision = decisions["decisions"][key]
        if not SWING.fullmatch(key):
            raise ValueError("Unexpected animation slot " + key)
        if len(slot["candidates"]) != len({r["id"] for r in slot["candidates"]}):
            raise ValueError("Duplicate candidate in " + key)
        allowed = {r["id"]: r for r in slot["candidates"] if r.get("eligible") is True}
        rejected = decision.get("rejected", [])
        if not isinstance(rejected, list) or not set(rejected).issubset({r["id"] for r in slot["candidates"]}):
            raise ValueError("Unexpected rejection for " + key)
        if decision["action"] == "keep" and not decision.get("selection"):
            continue
        if decision["action"] != "select":
            raise ValueError("Decision still pending or needs work for " + key)
        chosen = decision.get("selection")
        if chosen not in allowed or chosen in rejected:
            raise ValueError("Unreviewable or rejected candidate for " + key)
        keep[key] = allowed[chosen]
    return keep


def import_review(source, inputs, catalog, decisions, output):
    if catalog["inputs"] != inputs.sources or catalog["version"] != ja_select.VERSION:
        raise ValueError("Inputs or conversion version differ from the review")
    if catalog.get("saber"):
        from .ja_emitter import Single
        if catalog["saber"] != Single(inputs.base, inputs.base.humanoid()).info:
            raise ValueError("The reviewed player model or emitter changed")
    selected = validate_decisions(catalog, decisions)
    assembler = Assembler(source, inputs)
    built = {}
    for key, entry in selected.items():
        data, info = assembler.prepare(key, entry["record"], entry["align"])
        if info["id"] != entry["id"] or info["packedSha256"] != entry["packedSha256"]:
            raise ValueError("The reviewed poses changed for " + key)
        built[key] = (info["id"], data)
    return bundle(inputs, built, output, development=False)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("extracted", "base", "mod", "catalog", "decisions", "pack"):
        parser.add_argument(arg, type=Path)
    parser.add_argument("--cache")
    a = parser.parse_args()
    base = ja.JaBase(str(a.base))
    source = Game(str(a.extracted), a.cache)
    try:
        read = lambda path: json.loads(path.read_text(encoding="utf-8-sig"))
        if a.pack.exists() or a.pack.with_suffix(".json").exists():
            raise ValueError("Choose a new pack path")
        print(import_review(source, Inputs(base, a.mod), read(a.catalog), read(a.decisions), a.pack))
    finally:
        source.close()
        base.close()


if __name__ == "__main__":
    main()
