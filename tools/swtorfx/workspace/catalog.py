"""The catalogue: who uses which effect, in one file that is made from the index and the private lists in about a minute and searched in
milliseconds. It can be deleted at any time.

Every link has a reason, because not all of them are as sure as the others: a record that names the effect, an object, a place in a map, or
only words of a name.
"""

from __future__ import annotations

import csv
import glob
import json
import os
import re
import sqlite3
import threading
import time
import zlib
from contextlib import closing
from types import SimpleNamespace
from typing import Dict, Iterable, List, NamedTuple, Optional, Set, Tuple

import numpy as np

from .. import fxspec, graph, nodexml, resolve, tor, vpath
from . import Refused

VERSION = 3
SCHEMA = """
CREATE TABLE meta(name TEXT PRIMARY KEY, value TEXT);
CREATE TABLE item(id INTEGER PRIMARY KEY, key TEXT NOT NULL UNIQUE, kind TEXT, path TEXT, size INT, sha256 TEXT, display TEXT, counts TEXT, archive TEXT,
                  used_fx INT, used_abl INT, used_obj INT, used_map INT, use INT, sure INT, own INT, support INT, error TEXT);
CREATE TABLE value(id INTEGER PRIMARY KEY, kind INT, text TEXT, shown TEXT, found INT, n INT, UNIQUE(kind, text));
CREATE TABLE facet(value INT, item INT, reason INT, PRIMARY KEY(value, item, reason)) WITHOUT ROWID;
CREATE TABLE uses(item INT, target INT, PRIMARY KEY(item, target)) WITHOUT ROWID;
CREATE TABLE ability(n INTEGER PRIMARY KEY, id TEXT UNIQUE, fqn TEXT, name TEXT, use INT, sure INT, line TEXT);
CREATE TABLE look(n INTEGER PRIMARY KEY, id TEXT UNIQUE, fqn TEXT);
CREATE TABLE shows(ability INT, look INT, PRIMARY KEY(ability, look)) WITHOUT ROWID;
CREATE TABLE play(look INT, ability INT, stage INT, kind TEXT, name TEXT, item INT);
CREATE TABLE ability_value(value INT, ability INT, reason INT, PRIMARY KEY(value, ability)) WITHOUT ROWID;
CREATE TABLE package(n INTEGER PRIMARY KEY, id TEXT, fqn TEXT);
CREATE TABLE holds(package INT, ability INT, PRIMARY KEY(package, ability)) WITHOUT ROWID;
CREATE TABLE npc(n INTEGER PRIMARY KEY, fqn TEXT UNIQUE, name TEXT, low TEXT);
CREATE TABLE has(npc INT, package INT, PRIMARY KEY(npc, package)) WITHOUT ROWID;
CREATE TABLE problem(item INT, code TEXT, node INT, field TEXT, value TEXT);
"""
INDEXES = """
CREATE INDEX facet_item ON facet(item); CREATE INDEX uses_target ON uses(target); CREATE INDEX shows_look ON shows(look);
CREATE INDEX play_item ON play(item); CREATE INDEX play_look ON play(look); CREATE INDEX play_ability ON play(ability);
CREATE INDEX av_ability ON ability_value(ability); CREATE INDEX holds_ability ON holds(ability); CREATE INDEX has_package ON has(package);
CREATE INDEX problem_item ON problem(item);
"""
# kinds of values, named as the filters of a search
KINDS = {"bone": 1, "material": 2, "model": 3, "sound": 4, "type": 5, "part": 6, "owner": 7, "class": 10, "discipline": 11, "object": 12,
         "scene": 13, "map": 14, "script": 15, "problem": 16, "condition": 17}
RECORD, OBJECT, MAP, NAME, PATH = 1, 2, 3, 4, 5
REASONS = {RECORD: "record", OBJECT: "named by an object", MAP: "placed in a map", NAME: "words of a name", PATH: "the effect's path"}
USE = {"player": 1, "npc": 2, "companion": 4, "boss": 8, "environment": 16, "cinematic": 32, "shared": 64, "unknown": 128}
WHO = 63
STATUS = {"compiles": 1, "missing": 2, "problem": 4, "unplayed": 8, "nothing": 16, "limit": 32, "damaged": 64, "nopath": 128, "unlinked": 256}
SEEN = ("emitter", "model", "zap", "light", "projector", "follower")            # the kinds of parts that show something; other files are only started by emitters
CLASSES = ("sith_warrior", "sith_inquisitor", "jedi_knight", "jedi_consular", "bounty_hunter", "agent", "trooper", "smuggler")
SOURCES = ("index", "problems", "draws", "abilities", "styles", "users", "maps", "loose")
MAX_TERMS, MAX_QUERY = 20, 200

_FACTS = re.compile(rb'^(?:f (_fxTextureName|_fxProjectionTexture|_fxProjectionTexture_layer1|_fxFalloff|_fxIllumMap|_fxRampMap|'
                    rb'_fxStartLocBone|_fxTargetBoneName) "((?:[^"\\\n]|\\.)*)"|d "((?:[^"\\\n]|\\.)*)" "((?:[^"\\\n]|\\.)*)")$', re.M)
_BOSS = re.compile(r"\.boss(es)?[._]")
_TERM = re.compile(r'(-?)(?:([A-Za-z]+):)?(?:"([^"]*)"|(\S+))')


class Loose(NamedTuple):
    path: str
    file: str


def loose_files(config) -> Dict[str, Loose]:
    """Effects outside the archives, by key: each .fxspec of the folders named "loose" stands under /art/fx/fxspec/."""
    out = {}
    for folder in config.paths("loose"):
        for f in sorted(glob.glob(os.path.join(glob.escape(folder), "*.fxspec"))):
            p = vpath.fxspec(os.path.basename(f)).path
            out.setdefault("%016x" % tor.key(p), Loose(p, f))
    return out


def effect_path(name: str) -> str:
    """The path of an effect as the game's records name it, "" when it is no path."""
    try:
        return vpath.fxspec(name).path
    except vpath.PathError:
        return ""


def ability_use(fqn: str, packages: Iterable[Tuple[str, bool]]) -> List[Tuple[int, int, str]]:
    """(bit, reason, why) for an ability: first what its packages say, then what only its name says. packages: (name, somebody has it)."""
    out = []
    for p, held in packages:
        w = p.split(".")
        if len(w) > 1 and w[1] == "companion":
            out.append((USE["companion"], RECORD, p))
        elif w[0] == "apc" and w[1] in CLASSES:
            out.append((USE["player"], RECORD, p))
        elif w[0] == "apn" and held:
            out.append((USE["npc"], RECORD, p))
            if _BOSS.search(p + "."):
                out.append((USE["boss"], NAME, p))
    w = fqn.split(".")
    if len(w) > 1 and (w[1] in CLASSES or w[1] == "player"):
        out.append((USE["player"], NAME, fqn))
    if ".companion" in fqn:
        out.append((USE["companion"], NAME, fqn))
    if _BOSS.search(fqn + "."):
        out.append((USE["boss"], NAME, fqn))
    if fqn.startswith("abl.npc."):
        out.append((USE["npc"], NAME, fqn))
    return out


def path_use(path: str) -> List[Tuple[int, int, str]]:
    out = []
    if "/environments/" in path or "/strongholds/" in path:
        out.append((USE["environment"], PATH, path))
    if "/cinematics/" in path:
        out.append((USE["cinematic"], PATH, path))
    return out


def object_use(name: str) -> List[Tuple[int, int, str]]:
    kind = name.split(".")[0]
    return [(USE[u], OBJECT, name) for u, kinds in (("cinematic", ("cnv", "stg")), ("environment", ("dyn",))) if kind in kinds]


def title(word: str) -> str:
    return word.replace("_", " ").title()


def day(file: str) -> str:
    return time.strftime("%d %B %Y", time.localtime(os.path.getmtime(file))).lstrip("0")


class Build:
    """One run that makes the catalogue."""

    def __init__(self, config, db: sqlite3.Connection, job):
        self.config, self.db, self.job = config, db, job
        self.values: Dict[Tuple[int, str], int] = {}
        self.shown: List[Tuple[int, int, str, str]] = []
        self.found: Dict[int, Optional[int]] = {}
        self.facets: Set[Tuple[int, int, int]] = set()
        self.meta: Dict[str, str] = {}

    def value(self, kind: str, text: str, shown: str = "") -> int:
        low = text.lower()
        k = (KINDS[kind], low if not shown or shown.lower() in low else f"{low} {shown.lower()}")       # (found by both)
        i = self.values.get(k)
        if i is None:
            i = self.values[k] = len(self.values) + 1
            self.shown.append((i, k[0], k[1], shown or text))
        return i

    def facet(self, kind: str, text: str, item: int, reason: int = RECORD, shown: str = ""):
        self.facets.add((self.value(kind, text, shown), item, reason))

    def all(self):
        with closing(sqlite3.connect(f"file:{self.config.need('index')}?mode=ro", uri=True)) as self.index:
            self._all()

    def _all(self):
        steps = (self.files, self.parts, self.links, self.compiled, self.abilities, self.objects, self.maps, self.runs, self.assets, self.sums)
        for i, f in enumerate(steps):
            self.job.progress(f.__doc__, i / (len(steps) + 1))
            f()
        self.job.progress("writing the catalogue", len(steps) / (len(steps) + 1))
        self.write()

    # ---- the index ----
    def files(self):
        """reading the list of files"""
        self.meta["build"] = dict(self.index.execute("SELECT k, v FROM meta")).get("build", "")
        rows = self.index.execute("SELECT f.key, f.path, f.kind, f.size, f.sha256, coalesce(s.display, p.name), f.archive, f.error, p.type, s.script "
                                  "FROM file f LEFT JOIN spec s ON s.key=f.key LEFT JOIN prt p ON p.key=f.key WHERE f.kind IN ('fxspec', 'prt')").fetchall()
        there = {r[0] for r in rows}
        self.loose: Dict[str, fxspec.FxSpec] = {}
        for k, (path, file) in loose_files(self.config).items():
            if k in there:
                continue                            # (the game's own file counts)
            with open(file, "rb") as f:
                d = f.read()
            try:
                fx = self.loose[k] = fxspec.FxSpec(d, path)
                rows.append((k, path, "fxspec", fx.size, fx.sha256, fx.display_name, "loose", None, None, fx.master.control_script if fx.master else ""))
            except nodexml.FormatError as e:
                rows.append((k, path, "fxspec", len(d), "", "", "loose", str(e), None, ""))
        rows.sort(key=lambda r: r[0])
        self.items = rows
        self.of = {r[0]: i + 1 for i, r in enumerate(rows)}
        n = len(rows) + 1
        self.use, self.sure, self.support = np.zeros(n, np.int32), np.zeros(n, np.int32), np.zeros(n, np.int32)
        self.by_ability = np.zeros(n, np.int32)
        self.by_object, self.by_map, self.by_file = self.by_ability.copy(), self.by_ability.copy(), self.by_ability.copy()
        self.played = np.zeros(n, bool)
        self.counts: Dict[int, Dict[str, int]] = {}
        self.uses: Set[Tuple[int, int]] = set()
        self.problems: List[Tuple[int, str, int, str, str]] = []
        for i, r in enumerate(rows, 1):
            if r[1]:
                self.mark(i, path_use(r[1]))
            else:
                self.support[i] |= STATUS["nopath"]
            if r[7]:
                self.support[i] |= STATUS["damaged"]
                self.problems.append((i, "damaged", -1, "", r[7]))
            if r[8]:
                self.facet("type", r[8], i)
            if r[9]:
                self.facet("script", r[9], i)

    def mark(self, i: int, uses: List[Tuple[int, int, str]]):
        for bit, reason, _ in uses:
            self.use[i] |= bit
            if reason in (RECORD, OBJECT, MAP):
                self.sure[i] |= bit

    def part(self, i: int, list_: str, owner: str, attach: str, bone: str, resource: str):
        kind = graph.KIND_OF.get(list_, list_)
        c = self.counts.setdefault(i, {})
        c[kind] = c.get(kind, 0) + 1
        if owner:
            self.facet("owner", owner, i)
        if attach in ("CASTER", "TARGET", "NOTHING", "NOTARGET"):
            self.facet("owner", attach, i)
        if bone:
            for b in bone.split(","):
                if b.strip():
                    self.facet("bone", b.strip(), i)
        why = unplayed(kind, resource)
        if why:
            self.support[i] |= STATUS["unplayed"]
            self.problems.append((i, "not-played", -1, resource or kind, why))

    def parts(self):
        """reading the parts of the effects"""
        for key, list_, owner, attach, bone, resource in self.index.execute("SELECT key, list, owner, attach, bone, resource FROM part"):
            self.part(self.of[key], list_, owner, attach, bone, resource)
        for key, fx in self.loose.items():
            for it in [*fx.groups, *fx.parts()]:
                self.part(self.of[key], it.kind, it.owner, it.attach_to, it.attach_bone, it.resource)
        for i, c in self.counts.items():
            for kind in c:
                self.facet("part", kind, i)

    def link(self, i: int, field: str, original: str, target: Optional[str], key: Optional[str], rule: str, found: Optional[int]):
        if rule == "engine":
            return
        if rule in ("sound-event", "unknown") and field.split("[")[0] in resolve.SOUND_LISTS:
            for event in original.split(","):
                if event.strip():
                    self.facet("sound", event.strip(), i)
            return
        if not target:
            return self.problems.append((i, "unknown-kind", -1, field, original))
        kind = target.rpartition(".")[2]
        if kind in ("prt", "fxspec"):
            t = self.of.get(key)
            if t is not None:
                self.uses.add((i, t))
                return
        elif kind in ("dds", "gr2"):
            v = self.value("material" if kind == "dds" else "model", target)
            self.facets.add((v, i, RECORD))
            if found is not None:
                self.found[v] = found
        if found == 0:
            self.support[i] |= STATUS["missing"]
            self.problems.append((i, "missing-file", -1, field, target))

    def links(self):
        """reading what names what"""
        for key, field, original, target, target_key, rule, found in self.index.execute("SELECT key, field, original, target, target_key, rule, found FROM link"):
            self.link(self.of[key], field, original, target, target_key, rule, found)
        for key, fx in self.loose.items():
            for field, original, ref in resolve.links_of(fx):
                k = "%016x" % tor.key(ref.path) if ref and ref.path.startswith("/") else None
                self.link(self.of[key], field, original, ref.path if ref else None, k, ref.rule if ref else "unknown", None)
        for key, code, place, value in self.index.execute("SELECT key, code, place, value FROM diag WHERE code <> 'control-script-not-run'"):
            self.facet("problem", code, self.of[key])

    # ---- the private lists ----
    def compiled(self):
        """reading the compiled effects"""
        file = self.config.path("problems")
        if not file:
            return
        with closing(sqlite3.connect(f"file:{file}?mode=ro", uri=True)) as db:
            self.meta["problems day"] = day(file)
            for key, text, ok in db.execute("SELECT key, text, ok FROM g"):
                i = self.of.get(key)
                if i is None:
                    continue
                if ok:
                    self.support[i] |= STATUS["compiles"]
                for m in _FACTS.finditer(zlib.decompress(text) if text else b""):
                    if m[1] and m[2]:
                        self.fact(i, m[1].decode(), m[2].decode("utf-8", "replace").replace("\\\\", "\\"))
                    elif m[3]:
                        self.facet("condition", m[3].decode("utf-8", "replace") + "=" + m[4].decode("utf-8", "replace"), i)
            for key, code, node, field, value in db.execute("SELECT key, code, node, field, value FROM problem"):
                if key in self.of:
                    i = self.of[key]
                    self.support[i] |= STATUS["problem"]
                    self.facet("problem", code, i)
                    self.problems.append((i, code, node, field, value))

    def fact(self, i: int, field: str, text: str):
        if field.endswith(("Bone", "BoneName")):
            for b in text.split(","):
                if b.strip():
                    self.facet("bone", b.strip(), i)
        elif text.strip():
            try:
                self.facet("material", vpath.texture(text).path, i)
            except vpath.PathError:
                pass

    def item(self, name: str) -> Optional[int]:
        """The item that a record means by this name; its path, when the archives did not give it away before."""
        p = effect_path(name)
        i = self.of.get("%016x" % self.keys[p]) if p in self.keys else None
        if i is not None and self.items[i - 1][1] is None:
            self.items[i - 1] = (self.items[i - 1][0], p, *self.items[i - 1][2:])
            self.support[i] &= ~STATUS["nopath"]
            self.mark(i, path_use(p))
        return i

    def know(self, names: Iterable[str]):
        """Hashes the paths of these names together, which is much faster than one by one."""
        new = sorted({effect_path(n) for n in names} - {""} - set(self.keys))
        self.keys.update(zip(new, (int(k) for k in tor.keys(new)) if new else ()))

    def abilities(self):
        """reading abilities and appearances"""
        self.keys: Dict[str, int] = {}
        self.rows: Dict[str, list] = {t: [] for t in ("ability", "look", "shows", "play", "ability_value", "package", "holds", "npc", "has")}
        file = self.config.path("abilities")
        if not file:
            return
        by: Dict[str, List[dict]] = {"epp": [], "abl": [], "pack": [], "meta": []}
        with open(file, encoding="utf-8") as f:
            for ln in f:
                o = json.loads(ln)
                by.setdefault(o.get("t", ""), []).append(o)
        self.meta["abilities build"] = by["meta"][0].get("build", "") if by["meta"] else ""
        self.know(x[1] for o in by["epp"] for k in ("fx", "proj") for x in o.get(k, ()) if x[1])
        self.know(s for o in by["abl"] for s in o.get("fx", ()))
        looks: Dict[str, int] = {}
        played: Dict[int, Set[int]] = {}
        for n, o in enumerate(by["epp"], 1):
            looks[o["fqn"].lower()] = n
            self.rows["look"].append((n, o["id"], o["fqn"]))
            for kind in ("fx", "proj", "anim", "snd"):
                for x in o.get(kind, ()):
                    for name in (x[1:3] if kind == "anim" else x[1:2]):
                        if name:
                            i = self.item(name) if kind in ("fx", "proj") else None
                            self.rows["play"].append((n, None, x[0], kind, name, i))
                            if i:
                                played.setdefault(n, set()).add(i)
                                self.played[i] = True
        packages: Dict[str, List[Tuple[str, bool]]] = {}
        npcs: Dict[str, int] = {}
        numbers = {o["id"]: n for n, o in enumerate(by["abl"], 1)}
        for n, o in enumerate(by["pack"], 1):
            self.rows["package"].append((n, o["id"], o["fqn"]))
            for a in o["abl"]:
                if a in numbers:
                    packages.setdefault(a, []).append((o["fqn"], bool(o["npc"])))
                    self.rows["holds"].append((n, numbers[a]))
            for who in o["npc"]:
                m = npcs.get(who[0])
                if m is None:
                    m = npcs[who[0]] = len(npcs) + 1
                    self.rows["npc"].append((m, who[0], who[1] if len(who) > 1 else "", " ".join(who).lower()))
                self.rows["has"].append((m, n))
        names = self.styles()
        for n, o in enumerate(by["abl"], 1):
            mine = {looks[e.lower()] for e in o.get("epp", ()) if e.lower() in looks}
            items = {i for m in mine for i in played.get(m, ())}
            for s in o.get("fx", ()):
                i = self.item(s)
                self.rows["play"].append((None, n, 0, "fx", s, i))
                if i:
                    items.add(i)
            uses = ability_use(o["fqn"], packages.get(o["id"], ()))
            bits = sure = 0
            for bit, reason, _ in uses:
                bits |= bit
                sure |= bit if reason == RECORD else 0
            self.rows["ability"].append((n, o["id"], o["fqn"], o.get("name", ""), bits, sure, json.dumps(o, ensure_ascii=False, separators=(",", ":"))))
            self.rows["shows"] += [(n, m) for m in mine]
            groups = set()
            for p, _ in packages.get(o["id"], ()):
                w = p.split(".")
                if w[0] == "apc" and w[1] in CLASSES and len(w) > 2:
                    c = w[2] if len(w) > 3 else w[1]
                    groups.add(("class", c, names.get(c, title(c)), RECORD))
                    d = names.get(p) or title(w[3].removesuffix("_mods")) if len(w) > 3 else ""
                    if d and w[3] not in ("base", "utility"):
                        groups.add(("discipline", f"{d} ({names.get(c, title(c))})", "", RECORD))
            w = o["fqn"].split(".")
            if w[1:2] and w[1] in CLASSES:
                groups.add(("class", w[1], title(w[1]), NAME))
            why: Dict[int, int] = {}                # the surest reason counts
            for kind, text, shown, reason in groups:
                v = self.value(kind, text, shown)
                why[v] = min(reason, why.get(v, reason))
                self.facets.update((v, i, reason) for i in items)
            self.rows["ability_value"] += [(v, n, reason) for v, reason in why.items()]
            for i in items:
                self.by_ability[i] += 1
                self.mark(i, uses)

    def styles(self) -> Dict[str, str]:
        """The shown names of the Force classes (by their word) and of their disciplines (by their package)."""
        out = {}
        file = self.config.path("styles")
        if file:
            with open(file, encoding="utf-8") as f:
                for s in json.load(f)["styles"]:
                    out[s["style"]] = s["name"]
                    for d in s["disciplines"]:
                        out[d["package_fqn"]] = d["name"]
                        if d.get("mods_fqn"):
                            out[d["mods_fqn"]] = d["name"]
        return out

    def objects(self):
        """reading scenes and other objects"""
        file = self.config.path("users")
        if not file:
            return
        with open(file, encoding="utf-8", newline="") as f:
            for r in csv.DictReader(f, delimiter="\t", quoting=csv.QUOTE_NONE):
                i = self.of.get(r["hash"])
                if i is None:
                    continue
                if self.items[i - 1][1] is None:
                    self.know([r["path"]])
                    self.item(r["path"])
                scenes = [s for s in (r["scene_or_script_callers"] or "").split(";") if s]
                classes = [c.partition("=") for c in (r["object_classes"] or "").split(";") if c]
                self.by_object[i] += len(scenes) + sum(int(c[2] or 1) for c in classes)
                for s in scenes:
                    self.facet("scene", s, i, OBJECT)
                    self.mark(i, object_use(s))
                for s in {*(r["object_examples"] or "").split(";")} - {""}:
                    self.facet("object", s, i, OBJECT)
                    self.mark(i, object_use(s))
                for c in classes:
                    self.facet("object", c[0], i, OBJECT)

    def maps(self):
        """reading the extracted maps"""
        for folder in self.config.paths("maps"):
            for file in sorted(glob.glob(os.path.join(glob.escape(folder), "*", "extract", "effects.json"))):
                name = os.path.basename(os.path.dirname(os.path.dirname(file)))
                try:
                    with open(os.path.join(folder, name + ".json"), encoding="utf-8") as f:
                        shown = json.load(f).get("title") or name
                except (OSError, ValueError):
                    shown = name
                with open(file, encoding="utf-8") as f:
                    placed = [o["path"] for o in json.load(f) if o.get("path")]
                self.know(placed)
                for p in placed:
                    i = self.item(p)
                    if i:
                        self.by_map[i] += 1
                        self.facet("map", name, i, MAP, shown)
                        self.mark(i, [(USE["environment"], MAP, name)])

    def runs(self):
        """reading the last run over all effects"""
        last: Dict[str, Tuple[float, str, dict]] = {}
        for file in self.config.paths("draws"):
            if not file.endswith(".tsv"):
                continue
            at, on = os.path.getmtime(file), day(file)
            with open(file, encoding="utf-8", newline="") as f:
                for r in csv.DictReader(f, delimiter="\t", quoting=csv.QUOTE_NONE):
                    if r["key"] not in last or last[r["key"]][0] <= at:
                        last[r["key"]] = (at, on, r)
            if os.path.exists(file + ".problems"):
                with open(file + ".problems", encoding="utf-8", errors="replace") as f:
                    lines = [ln.strip().split(": ", 2) for ln in f if ln.startswith("/")]
                for w in lines:
                    i = self.of.get("%016x" % tor.key(w[0])) if len(w) == 3 else None
                    row = (i, "value-not-read", -1, w[1], f"{w[2]} (run of {on})") if i else None
                    if row and not any(p[0] == i and p[1:4] == row[1:4] for p in self.problems[-200:]):
                        self.support[i] |= STATUS["problem"]
                        self.facet("problem", "value-not-read", i)
                        self.problems.append(row)
            self.meta["draws day"] = on
        for key, (_, on, r) in last.items():
            i = self.of.get(key)
            if i is None:
                continue
            if not any(int(r[c]) for c in ("sprites", "strips", "meshes", "lamps", "points")):
                own = self.counts.get(i, {})
                if own.get("projector") or not any(own.get(k) for k in SEEN):
                    continue                        # (that run did not count what projectors show; sounds, movers and the like show nothing)
                self.support[i] |= STATUS["nothing"]
                self.problems.append((i, "drew-nothing", -1, "", f"in the run of {on} no sprite, arc, ribbon, model or light was drawn in {r['frames']} frames"))
            if int(r["dropped"]) or int(r["wild"]):
                self.support[i] |= STATUS["limit"]
                self.problems.append((i, "over-a-limit", -1, "", f"run of {on}: {r['dropped']} things left out, {r['wild']} impossible numbers"))

    def assets(self):
        """asking the archives for textures and models"""
        folder = self.config.path("assets")
        self.meta["installed"] = ""
        if not folder:
            return
        a = tor.Archives(folder)
        self.meta["installed"] = a.build()
        ask = [(i, text) for i, kind, text, _ in self.shown if kind in (KINDS["material"], KINDS["model"])]
        if ask:
            has = a.has(tor.keys([t for _, t in ask]))
            self.found = {i: int(h) for (i, _), h in zip(ask, has)}

    def sums(self):
        """working out who uses what through others"""
        gone = {v for v, f in self.found.items() if f == 0}
        told = {(p[0], p[4]) for p in self.problems if p[1] == "missing-file"}
        text = {i: t for i, _, t, _ in self.shown}
        for v, i, _ in self.facets:
            if v in gone and (i, text[v]) not in told:
                self.support[i] |= STATUS["missing"]
                self.problems.append((i, "missing-file", -1, "", text[v]))
        pairs = np.array(sorted(self.uses), np.int64).reshape(-1, 2)
        item, target = pairs[:, 0], pairs[:, 1]
        np.add.at(self.by_file, target, 1)
        own = self.use.copy()
        for bits, a, b in ((self.use, target, item), (self.sure, target, item), (self.support, item, target)):
            keep = STATUS["missing"] if bits is self.support else WHO
            while True:
                before = bits.copy()
                np.bitwise_or.at(bits, a, before[b] & keep)
                if (bits == before).all():
                    break
        who = self.use & WHO
        many = np.array([bin(x).count("1") for x in range(WHO + 1)])[who]
        self.use[many > 1] |= USE["shared"]
        self.use[many == 0] |= USE["unknown"]
        self.own = own
        if self.config.path("abilities") and self.config.path("users"):
            alone = (self.by_file == 0) & (self.by_ability == 0) & (self.by_object == 0) & (self.by_map == 0) & ~self.played
            self.support[alone] |= STATUS["unlinked"]

    def write(self):
        db = self.db
        db.executescript("PRAGMA synchronous=OFF; PRAGMA journal_mode=OFF; BEGIN;" + SCHEMA)
        n = lambda a, i: int(a[i])
        db.executemany("INSERT INTO item VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)",
                       ((i, r[0], r[2], r[1], r[3], r[4], r[5] or "", json.dumps(self.counts.get(i, {}), separators=(",", ":")), r[6], n(self.by_file, i),
                         n(self.by_ability, i), n(self.by_object, i), n(self.by_map, i), n(self.use, i), n(self.sure, i), n(self.own, i), n(self.support, i), r[7])
                        for i, r in enumerate(self.items, 1)))
        count: Dict[int, int] = {}
        last = None
        rows = sorted(self.facets)
        for v, i, _ in rows:
            if (v, i) != last:
                count[v] = count.get(v, 0) + 1
                last = (v, i)
        db.executemany("INSERT INTO value VALUES(?,?,?,?,?,?)", ((i, k, t, s, self.found.get(i), count.get(i, 0)) for i, k, t, s in self.shown))
        db.executemany("INSERT INTO facet VALUES(?,?,?)", rows)
        db.executemany("INSERT INTO uses VALUES(?,?)", sorted(self.uses))
        for table, got in self.rows.items():
            if got:
                db.executemany(f"INSERT OR IGNORE INTO {table} VALUES({','.join('?' * len(got[0]))})", got)
        db.executemany("INSERT INTO problem VALUES(?,?,?,?,?)", self.problems)
        db.executemany("INSERT INTO meta VALUES(?,?)", self.meta.items())
        db.commit()
        db.executescript("BEGIN;" + INDEXES + "COMMIT;")


def unplayed(kind: str, resource: str) -> str:
    """Why the engine does not play this part, "" when it does."""
    low = (resource or "").strip().lower()
    if kind == "follower":
        return "followers are not drawn yet"
    if kind == "model" and low and not low.endswith(".gr2"):
        return "a model that is no .gr2"
    if kind in ("sound", "sound3d") and low and not any(e.strip().startswith("play_") for e in low.split(",")):
        return "no sound event to play"
    if kind not in graph.KIND_OF.values():
        return "a kind of part that is not known"
    return ""


def across(pairs: np.ndarray, mask: np.ndarray, n: int) -> np.ndarray:
    """What the marked ones of the first kind are paired with, out of n of the second."""
    out = np.zeros(n, bool)
    out[pairs[1][mask[pairs[0]]]] = True
    return out


class Memory:
    """What a search needs of every item, loaded once."""

    def __init__(self, db: sqlite3.Connection):
        rows = db.execute("SELECT id, key, path, display, kind, use, sure, support FROM item ORDER BY id").fetchall()
        self.n = len(rows) + 1
        self.key = [""] + [r[1] for r in rows]
        self.of = {r[1]: r[0] for r in rows}
        self.path = [""] + [r[2] or "" for r in rows]
        self.name = [""] + [(r[3] or "").lower() for r in rows]
        self.low = [""] + [f"{r[2] or ''} {r[1]} {(r[3] or '').lower()}" for r in rows]
        # the usual order: short paths first, files without a path last
        self.order = np.zeros(self.n, np.int32)
        self.order[[r[0] for r in sorted(rows, key=lambda r: (r[2] is None, len(r[2] or ""), r[2] or "", r[1]))]] = np.arange(self.n - 1)
        self.kind = np.array([0] + [1 if r[4] == "fxspec" else 2 for r in rows], np.int8)
        self.use, self.sure, self.support = (np.array([0] + [r[c] for r in rows], np.int32) for c in (5, 6, 7))
        got = db.execute("SELECT n, id, fqn, name, use, sure FROM ability ORDER BY n").fetchall()
        self.abl_n = len(got) + 1
        self.abl_low = [""] + [f"{r[2].lower()} {r[1]} {r[3].lower()}" for r in got]
        self.abl_name = [""] + [r[3].lower() for r in got]
        self.abl_use, self.abl_sure = (np.array([0] + [r[c] for r in got], np.int32) for c in (4, 5))
        # who has what and what shows what, as pairs of numbers: page by page from a slow disk this took a minute
        pairs = lambda sql: np.array(db.execute(sql).fetchall(), np.int32).reshape(-1, 2).T
        self.look_n, self.pack_n = (db.execute(f"SELECT coalesce(max(n), 0) + 1 FROM {t}").fetchone()[0] for t in ("look", "package"))
        self.shows, self.look_plays = pairs("SELECT ability, look FROM shows"), pairs("SELECT DISTINCT look, item FROM play WHERE look IS NOT NULL AND item IS NOT NULL")
        self.abl_plays = pairs("SELECT DISTINCT ability, item FROM play WHERE ability IS NOT NULL AND item IS NOT NULL")
        self.holds, self.has = pairs("SELECT package, ability FROM holds"), pairs("SELECT npc, package FROM has")
        self.npc_low = [""] + [r[0] for r in db.execute("SELECT low FROM npc ORDER BY n")]


def bits(names: Dict[str, int], text: str, filter_: str) -> int:
    if text not in names:
        raise Refused(f"{filter_}: there is no '{text}', only {', '.join(names)}", 400, "bad-search")
    return names[text]


class Catalog:
    def __init__(self, config):
        self.config = config
        self.file = os.path.join(config.cache, "workspace.sqlite")
        self.lock = threading.Lock()
        self.memory: Optional[Memory] = None

    # ---- the file ----
    def _sources(self) -> Dict[str, list]:
        """What the catalogue is made from, with size and time: a difference makes it old."""
        out = {}
        for name in SOURCES:
            files = self.config.paths(name) if name in ("draws", "maps", "loose") else [p for p in [self.config.path(name)] if p]
            if name == "maps":
                files = sorted(f for p in files for f in glob.glob(os.path.join(glob.escape(p), "*", "extract", "effects.json")))
            elif name == "loose":
                files = [x.file for x in loose_files(self.config).values()]
            out[name] = [[os.path.relpath(f, self.config.work), os.path.getsize(f), os.stat(f).st_mtime_ns] for f in files]
        return out

    def open(self) -> sqlite3.Connection:
        """A connection for one answer; to be closed, so that a new catalogue can take the place of the old one."""
        if self._meta("version") != str(VERSION):
            raise Refused("the catalogue is not made yet", 503, "no-catalogue")
        return sqlite3.connect(f"file:{self.file}?mode=ro", uri=True)

    def _meta(self, name: str) -> Optional[str]:
        if not os.path.exists(self.file):
            return None
        try:
            with closing(sqlite3.connect(f"file:{self.file}?mode=ro", uri=True)) as db:
                r = db.execute("SELECT value FROM meta WHERE name=?", (name,)).fetchone()
        except sqlite3.Error:
            return None
        return r[0] if r else None

    def state(self) -> str:
        if self._meta("version") != str(VERSION):
            return "none"
        return "old" if self.changed() else "ready"

    def changed(self) -> List[str]:
        was, now = json.loads(self._meta("sources") or "{}"), self._sources()
        return [n for n in SOURCES if was.get(n) != now[n]]

    def status(self) -> dict:
        state = self.state()
        if state == "none":
            return {"state": state}
        with closing(self.open()) as db:
            meta = dict(db.execute("SELECT name, value FROM meta"))
        return {"state": state, "changed": self.changed() if state == "old" else [], "made": meta["made"], "seconds": float(meta["seconds"]), "build": meta["build"],
                "installed": self.installed(), "abilities_build": meta.get("abilities build", ""), "run_day": meta.get("draws day", ""), "run_old": self.run_is_old(),
                "problems_day": meta.get("problems day", ""), "counts": json.loads(meta["counts"])}

    def run_is_old(self) -> bool:
        """Whether swfx_tool has been built again since the last run over all effects: what that found may be different now."""
        tool, runs = self.config.path("tool"), self.config.paths("draws")
        return bool(tool and runs) and os.path.getmtime(tool) > max(map(os.path.getmtime, runs))

    def installed(self) -> str:
        """The build of the game that is on this PC now, "" when it is not known."""
        folder = self.config.path("assets")
        names = sorted(n for n in os.listdir(folder) if n.lower().endswith(".tor")) if folder else []
        return tor.Archives.build(SimpleNamespace(assets=folder, names=names)) if names else ""

    def build(self, job) -> dict:
        t0 = time.time()
        sources = self._sources()                   # (before reading: a file that changes meanwhile makes the result old, not wrong)
        part = self.file + ".part"
        if os.path.exists(part):
            os.remove(part)
        db = sqlite3.connect(part)
        try:
            b = Build(self.config, db, job)
            b.all()
            counts = {**dict(db.execute("SELECT kind, count(*) FROM item GROUP BY kind")), "abilities": db.execute("SELECT count(*) FROM ability").fetchone()[0]}
            db.executemany("INSERT INTO meta VALUES(?,?)", (("counts", json.dumps(counts)), ("version", str(VERSION)), ("sources", json.dumps(sources)), ("made", time.strftime("%Y-%m-%d %H:%M")),
                                                            ("seconds", f"{time.time() - t0:.1f}")))
            db.commit()
        finally:
            db.close()
        for left in range(100, -1, -1):             # an answer that is just being made still has the old file open
            try:
                os.replace(part, self.file)
                break
            except PermissionError:
                if not left:
                    raise
                time.sleep(0.1)
        with self.lock:
            self.memory = None
        return {"items": len(b.items), "seconds": round(time.time() - t0, 1)}

    def _load(self, db: sqlite3.Connection) -> Memory:
        with self.lock:
            if self.memory is None:
                with open(self.file, "rb", 0) as f:                                  # in one go: a busy hard disk is very slow at single pages
                    while f.read(1 << 22):
                        pass
                self.memory = Memory(db)
            return self.memory

    def warm(self):
        """Reads what a search needs before the first one asks for it."""
        try:
            with closing(self.open()) as db:
                self._load(db)
        except (OSError, Refused, sqlite3.Error):
            pass                                                                     # the first search says what is wrong

    # ---- searching ----
    @staticmethod
    def terms(q: str) -> List[Tuple[bool, str, str]]:
        """(excluded, filter or "", text) for each word."""
        if len(q) > MAX_QUERY:
            raise Refused(f"a search has at most {MAX_QUERY} characters", 400, "bad-search")
        out = []
        for minus, key, quoted, word in _TERM.findall(q):
            text = (quoted or word).lower().strip()
            if text:
                out.append((bool(minus), key.lower(), text))
        if len(out) > MAX_TERMS:
            raise Refused(f"a search has at most {MAX_TERMS} words", 400, "bad-search")
        return out

    def _facet(self, db, m: Memory, kind: str, text: str) -> np.ndarray:
        return self._mask(m.n, db.execute("SELECT DISTINCT f.item FROM value v CROSS JOIN facet f ON f.value=v.id WHERE v.kind=? AND instr(v.text, ?)", (KINDS[kind], text)))

    @staticmethod
    def _mask(n: int, ids) -> np.ndarray:
        out = np.zeros(n, bool)
        ids = [r[0] for r in ids]
        out[ids] = True
        return out

    @staticmethod
    def _through(db, m: Memory, mask: np.ndarray, up: bool, itself: bool = True) -> np.ndarray:
        """Everything that uses these files, or (up false) that they use, at any depth."""
        a, b = ("target", "item") if up else ("item", "target")
        out, todo = np.zeros(m.n, bool), np.nonzero(mask)[0].tolist()
        seen = mask.copy()
        while todo:
            step, todo = todo[:500], todo[500:]
            for (i,) in db.execute(f"SELECT DISTINCT {b} FROM uses WHERE {a} IN ({','.join('?' * len(step))})", step):
                out[i] = True
                if not seen[i]:
                    seen[i] = True
                    todo.append(i)
        return out | mask if itself else out

    @staticmethod
    def _of_abilities(m: Memory, where: np.ndarray) -> np.ndarray:
        """The effects that these abilities play."""
        return across(m.look_plays, across(m.shows, where, m.look_n), m.n) | across(m.abl_plays, where, m.n)

    @staticmethod
    def _abilities_of_npc(m: Memory, text: str) -> np.ndarray:
        return across(m.holds, across(m.has, np.fromiter((text in s for s in m.npc_low), bool, len(m.npc_low)), m.pack_n), m.abl_n)

    def _filter(self, db, m: Memory, key: str, text: str) -> np.ndarray:
        words = lambda rows: np.fromiter((text in s for s in rows), bool, len(rows))
        if key == "":
            got = words(m.low)
            return got | self._filter(db, m, "id", text) if re.fullmatch(r"[0-9]{15,20}", text) else got
        if key == "path":
            return words(m.path)
        if key == "name":
            return words(m.name)
        if key == "id":
            if re.fullmatch(r"[0-9]{17,20}", text):
                return self._of_abilities(m, self._mask(m.abl_n, db.execute("SELECT n FROM ability WHERE id=?", (text,))))
            return np.fromiter((s.startswith(text) for s in m.key), bool, m.n)
        if key in ("ability", "fqn"):
            return self._of_abilities(m, words(m.abl_low))
        if key == "npc":
            by_name = np.fromiter((s.startswith("abl.npc.") and text in s for s in m.abl_low), bool, m.abl_n)
            return self._of_abilities(m, self._abilities_of_npc(m, text) | by_name)
        if key == "appearance":
            return self._mask(m.n, db.execute("SELECT DISTINCT p.item FROM look l JOIN play p ON p.look=l.n WHERE instr(lower(l.fqn), ?) AND p.item IS NOT NULL", (text,)))
        if key == "animation":
            return self._mask(m.n, db.execute("SELECT DISTINCT p.item FROM (SELECT DISTINCT look FROM play WHERE kind='anim' AND instr(lower(name), ?)) a "
                                              "JOIN play p ON p.look=a.look WHERE p.item IS NOT NULL", (text,)))
        if key in ("material", "model", "sound"):
            return self._through(db, m, self._facet(db, m, key, text), True)
        if key in KINDS:
            return self._facet(db, m, key, text)
        if key == "use":
            return m.use & bits(USE, text, key) != 0
        if key == "only":
            return m.use & WHO == bits({k: v for k, v in USE.items() if v & WHO}, text, key)
        if key == "status":
            return m.support & bits(STATUS, text, key) != 0
        if key == "kind":
            return m.kind == bits({"effect": 1, "particle": 2}, text, key)
        if key in ("uses", "by"):
            return self._through(db, m, words(m.path), key == "uses", itself=False)
        raise Refused(f"there is no filter '{key}:', only " + ", ".join(FILTERS), 400, "bad-search")

    def find(self, db, q: str, kind: str = "") -> Tuple[np.ndarray, Memory, List[str]]:
        """The numbers of the items that fit, in the usual order; the plain words of the search."""
        m = self._load(db)
        got = np.ones(m.n, bool) if kind in ("", "all") else m.kind == bits({"fxspec": 1, "prt": 2}, kind, "kind")
        got[0] = False
        plain = []
        for minus, key, text in self.terms(q):
            hit = self._filter(db, m, key, text)
            got &= ~hit if minus else hit
            if not key and not minus:
                plain.append(text)
        ids = np.nonzero(got)[0]
        return ids[np.argsort(m.order[ids])], m, plain

    def search(self, q: str, kind: str = "", sort: str = "", start: int = 0, n: int = 200) -> dict:
        t0 = time.perf_counter()
        with closing(self.open()) as db:
            ids, m, plain = self.find(db, q, kind)
            if sort in ("size", "uses"):
                of = {r[0]: r[1] for r in db.execute("SELECT id, " + ("size" if sort == "size" else "used_fx+used_abl+used_obj+used_map") + " FROM item")}
                ids = np.array(sorted(ids.tolist(), key=lambda i: -of[i]), np.int64)
            elif sort:
                raise Refused("sort is empty, size or uses")
            elif len(plain) == 1:
                whole = re.compile(f"(?<![a-z0-9]){re.escape(plain[0])}(?![a-z0-9])")

                def far(i: int) -> int:                                              # the name itself, whole words of it, its beginning, any place in it, the folder
                    stem = m.path[i].rpartition("/")[2].rpartition(".")[0]
                    return 0 if plain[0] in (stem, m.name[i]) else 1 if whole.search(stem) else 2 if stem.startswith(plain[0]) else 3 if plain[0] in stem else 4
                ids = np.array(sorted(ids.tolist(), key=far), np.int64)
            page = ids[start:start + n].tolist()
            rows = {r[0]: r[1:] for r in db.execute("SELECT id, key, kind, path, display, use, sure, support, used_fx, used_abl, used_obj, used_map, counts FROM item "
                                                    f"WHERE id IN ({','.join('?' * len(page))})", page)}
        return {"total": int(len(ids)), "ms": round((time.perf_counter() - t0) * 1000, 1), "rows": [[*rows[i][:-1], json.loads(rows[i][-1])] for i in page]}

    def facets(self, kind: str, q: str, n: int) -> dict:
        if kind not in KINDS:
            raise Refused("there is no such list, only " + ", ".join(KINDS))
        with closing(self.open()) as db:
            rows = db.execute("SELECT text, shown, n FROM value WHERE kind=? AND n>0 AND instr(text, ?) ORDER BY n DESC, text LIMIT ?", (KINDS[kind], q.lower().strip(), n)).fetchall()
            total = db.execute("SELECT count(*) FROM value WHERE kind=? AND n>0 AND instr(text, ?)", (KINDS[kind], q.lower().strip())).fetchone()[0]
        return {"kind": kind, "total": total, "rows": rows}

    # ---- abilities ----
    def find_abilities(self, db, q: str) -> np.ndarray:
        m = self._load(db)
        got = np.ones(m.abl_n, bool)
        got[0] = False
        for minus, key, text in self.terms(q):
            words = lambda rows: np.fromiter((text in s for s in rows), bool, m.abl_n)
            if key in ("", "fqn", "id", "ability"):
                hit = words(m.abl_low)
            elif key == "name":
                hit = words(m.abl_name)
            elif key in ("class", "discipline"):
                hit = self._mask(m.abl_n, db.execute("SELECT DISTINCT a.ability FROM value v CROSS JOIN ability_value a ON a.value=v.id WHERE v.kind=? AND instr(v.text, ?)", (KINDS[key], text)))
            elif key == "npc":
                hit = self._abilities_of_npc(m, text)
            elif key in ("effect", "appearance", "animation"):
                what = {"effect": "p.kind IN ('fx','proj') AND instr(lower(p.name), ?)", "animation": "p.kind='anim' AND instr(lower(p.name), ?)", "appearance": "instr(lower(l.fqn), ?)"}[key]
                hit = self._mask(m.abl_n, db.execute(f"SELECT DISTINCT s.ability FROM play p JOIN look l ON l.n=p.look JOIN shows s ON s.look=l.n WHERE {what}", (text,)))
                if key == "effect":
                    hit |= self._mask(m.abl_n, db.execute("SELECT DISTINCT ability FROM play WHERE ability IS NOT NULL AND instr(lower(name), ?)", (text,)))
            elif key in ("use", "only"):
                hit = m.abl_use & bits(USE, text, key) != 0 if key == "use" else m.abl_use & WHO == bits({k: v for k, v in USE.items() if v & WHO}, text, key)
            else:
                raise Refused(f"there is no filter '{key}:' for abilities, only " + ", ".join(ABILITY_FILTERS), 400, "bad-search")
            got &= ~hit if minus else hit
        return np.nonzero(got)[0]

    def abilities(self, q: str, start: int = 0, n: int = 200) -> dict:
        t0 = time.perf_counter()
        with closing(self.open()) as db:
            ids = self.find_abilities(db, q).tolist()
            words = [t for minus, key, t in self.terms(q) if not minus and key in ("", "name")]
            m = self._load(db)
            ids.sort(key=lambda i: (m.abl_name[i] != " ".join(words), not m.abl_name[i], m.abl_use[i] & 1 == 0, len(m.abl_low[i]), m.abl_low[i]))
            page = ids[start:start + n]
            rows = {r[0]: r[1:] for r in db.execute("SELECT a.n, a.id, a.fqn, a.name, a.use, a.sure, (SELECT count(DISTINCT p.item) FROM shows s JOIN play p ON p.look=s.look "
                                                    f"WHERE s.ability=a.n), a.line FROM ability a WHERE a.n IN ({','.join('?' * len(page))})", page)}
        out = []
        for i in page:
            *r, line = rows[i]
            o = json.loads(line)
            out.append([*r, {k: o[k] for k in ("cast", "channel", "cooldown", "range", "target") if k in o}])
        return {"total": len(ids), "ms": round((time.perf_counter() - t0) * 1000, 1), "rows": out}

    def ability(self, db, number: str) -> Optional[dict]:
        """One line of abilities.jsonl, with who has it."""
        r = db.execute("SELECT n, line, name, fqn FROM ability WHERE id=?", (number,)).fetchone()
        if r is None:
            return None
        o = json.loads(r[1])
        packs = db.execute("SELECT p.n, p.fqn, (SELECT count(*) FROM has WHERE package=p.n) FROM holds h JOIN package p ON p.n=h.package WHERE h.ability=? ORDER BY p.fqn", (r[0],)).fetchall()
        o["use"] = [[b, REASONS[why], text] for b, why, text in ability_use(o["fqn"], [(p[1], p[2] > 0) for p in packs])]
        o["packages"] = [p[1] for p in packs]
        o["groups"] = [[k, s, REASONS[why]] for k, s, why in db.execute("SELECT v.kind, v.shown, a.reason FROM ability_value a JOIN value v ON v.id=a.value WHERE a.ability=? ORDER BY 1, 2", (r[0],))]
        npcs = "FROM holds h JOIN has a ON a.package=h.package JOIN npc n ON n.n=a.npc WHERE h.ability=?"
        o["npcs"] = {"total": db.execute("SELECT count(DISTINCT n.n) " + npcs, (r[0],)).fetchone()[0],
                     "rows": db.execute("SELECT DISTINCT n.fqn, n.name " + npcs + " ORDER BY 1 LIMIT 100", (r[0],)).fetchall()}
        o["same_name"] = [list(x) for x in db.execute("SELECT id, fqn, line FROM ability WHERE name=? AND id<>? ORDER BY length(fqn), fqn", (r[2], number))] if r[2] else []
        o["effects"] = self.effects_of(db, [r[0]])
        return o

    def effects_of(self, db, abilities: List[int]) -> List[Tuple[str, str]]:
        """(key, path) of what these abilities play."""
        m = self._load(db)
        where = np.zeros(m.abl_n, bool)
        where[abilities] = True
        return [(m.key[i], m.path[i]) for i in sorted(np.nonzero(self._of_abilities(m, where))[0].tolist(), key=m.order.__getitem__)]

    @staticmethod
    def gone_of(db, number: str) -> List[str]:
        """The effects that an ability names and the archives do not have."""
        got = db.execute("SELECT DISTINCT p.name FROM ability a JOIN shows s ON s.ability=a.n JOIN play p ON p.look=s.look WHERE a.id=?1 AND p.item IS NULL AND p.kind IN ('fx','proj') "
                         "UNION SELECT p.name FROM ability a JOIN play p ON p.ability=a.n WHERE a.id=?1 AND p.item IS NULL AND p.kind IN ('fx','proj') ORDER BY 1", (number,))
        return [effect_path(r[0]) or r[0] for r in got]

    def sums_of(self, db, keys: Iterable[str]) -> Dict[str, str]:
        """key -> SHA-256 of these effects and of the effects that they start, at any depth."""
        m = self._load(db)
        mask = np.zeros(m.n, bool)
        mask[[m.of[k] for k in keys if k in m.of]] = True
        ids = np.nonzero(self._through(db, m, mask, False) & (m.kind == 1))[0].tolist()
        out: Dict[str, str] = {}
        for k in range(0, len(ids), 500):
            step = ids[k:k + 500]
            out.update(db.execute(f"SELECT key, sha256 FROM item WHERE id IN ({','.join('?' * len(step))})", step))
        return out

    def there(self, names: Iterable[str]) -> Set[str]:
        """Which of these names of effects, as a record or an .ability file has them, are in the catalogue."""
        with closing(self.open()) as db:
            m = self._load(db)
        paths = {n: effect_path(n) for n in names}
        return {n for n, p in paths.items() if p and "%016x" % tor.key(p) in m.of}

    # ---- one item ----
    def item(self, db, key: str) -> dict:
        c = db.execute("SELECT * FROM item WHERE key=?", (key,))
        r = c.fetchone()
        if r is None:
            raise Refused("there is no such effect or particle in the index", 404, "no-effect")
        return dict(zip((d[0] for d in c.description), r))

    def _player(self, db, i: int, n: int) -> List[tuple]:
        """(ability number, record, name, title, appearance, stage, how) of the abilities that play an item."""
        return db.execute("SELECT a.n, a.id, a.fqn, a.name, l.fqn, p.stage, p.kind FROM play p JOIN look l ON l.n=p.look JOIN shows s ON s.look=l.n JOIN ability a ON a.n=s.ability "
                          "WHERE p.item=?1 UNION ALL SELECT a.n, a.id, a.fqn, a.name, NULL, p.stage, p.kind FROM play p JOIN ability a ON a.n=p.ability WHERE p.item=?1 "
                          "ORDER BY 3, 6 LIMIT ?2", (i, n)).fetchall()

    def reasons(self, db, it: dict) -> List[dict]:
        """For each kind of use: why we say so. What only comes from the files that start this one says through which."""
        why: Dict[int, List[Tuple[int, str]]] = {}

        def add(got):
            for bit, reason, text in got:
                why.setdefault(bit, []).append((reason, text))
        add(path_use(it["path"] or ""))
        packs: Dict[int, list] = {}
        for a in {(r[0], r[2]) for r in self._player(db, it["id"], 2000)}:
            packs[a[0]] = [(p, h > 0) for p, h in db.execute("SELECT p.fqn, (SELECT count(*) FROM has WHERE package=p.n) FROM holds h JOIN package p ON p.n=h.package WHERE h.ability=?", (a[0],))]
            mine = {}                                           # one reason for each use of an ability: the surest
            for b, r, t in sorted(ability_use(a[1], packs[a[0]])):
                mine.setdefault(b, (b, r, t if t == a[1] else f"{a[1]} in {t}"))
            add(mine.values())
        for shown, kind in db.execute("SELECT v.shown, v.kind FROM facet f JOIN value v ON v.id=f.value WHERE f.item=? AND v.kind IN (?,?,?)", (it["id"], KINDS["scene"], KINDS["object"], KINDS["map"])):
            add([(USE["environment"], MAP, shown)] if kind == KINDS["map"] else object_use(shown))
        out = []
        for name, bit in USE.items():
            if not (it["use"] & bit and bit & WHO):
                continue
            got = sorted(set(why.get(bit, [])))
            if got:
                out.append({"use": name, "sure": got[0][0] in (RECORD, OBJECT, MAP), "reason": REASONS[got[0][0]], "from": [t for r, t in got if r == got[0][0]][:3], "more": max(0, len(got) - 3)})
                continue
            up = db.execute("SELECT i.key, coalesce(i.path, i.key) FROM uses u JOIN item i ON i.id=u.item WHERE u.target=? AND i.use & ? ORDER BY i.path IS NULL, length(i.path), i.path, i.key LIMIT 1", (it["id"], bit)).fetchone()
            out.append({"use": name, "sure": bool(it["sure"] & bit), "reason": "through a file that starts it", "from": [up[1]] if up else [], "through": up[0] if up else None, "more": 0})
        return out

    def problems(self, db, i: int) -> List[dict]:
        return [dict(zip(("code", "node", "field", "value"), r)) for r in db.execute("SELECT DISTINCT code, node, field, value FROM problem WHERE item=?", (i,))]

    def found(self, db, texts: Iterable[str]) -> Dict[str, Optional[int]]:
        """Whether textures and models are in the archives: 1, 0, None = never asked."""
        texts = list(texts)
        out: Dict[str, Optional[int]] = {}
        for k in range(0, len(texts), 500):
            step = texts[k:k + 500]
            out.update(db.execute(f"SELECT text, found FROM value WHERE kind IN (2, 3) AND text IN ({','.join('?' * len(step))})", step))
        return out

    def callers(self, key: str, n: int) -> dict:
        with closing(self.open()) as db:
            it = self.item(db, key)
            i = it["id"]
            out = {}
            for name, kind in (("effects", "fxspec"), ("particles", "prt")):
                where = "FROM uses u JOIN item i ON i.id=u.item WHERE u.target=? AND i.kind=?"
                out[name] = {"total": db.execute("SELECT count(*) " + where, (i, kind)).fetchone()[0],
                             "rows": db.execute(f"SELECT i.key, i.path, i.display {where} ORDER BY i.path IS NULL, length(i.path), i.path, i.key LIMIT ?", (i, kind, n)).fetchall()}
            places = db.execute("SELECT (SELECT count(*) FROM play p JOIN shows s ON s.look=p.look WHERE p.item=?1) + (SELECT count(*) FROM play WHERE item=?1 AND ability IS NOT NULL)", (i,)).fetchone()[0]
            out["abilities"] = {"total": places, "abilities": it["used_abl"], "rows": [r[1:] for r in self._player(db, i, n)]}
            alone = "FROM play p JOIN look l ON l.n=p.look WHERE p.item=? AND NOT EXISTS (SELECT 1 FROM shows s WHERE s.look=l.n)"
            out["appearances"] = {"total": db.execute("SELECT count(DISTINCT l.n) " + alone, (i,)).fetchone()[0],
                                  "rows": db.execute(f"SELECT DISTINCT l.id, l.fqn, p.stage, p.kind {alone} ORDER BY l.fqn LIMIT ?", (i, n)).fetchall()}
            for name in ("scene", "object", "map"):
                where = "FROM facet f JOIN value v ON v.id=f.value WHERE f.item=? AND v.kind=?"
                out[name + "s"] = {"total": db.execute("SELECT count(*) " + where, (i, KINDS[name])).fetchone()[0],
                                   "rows": db.execute(f"SELECT v.shown {where} ORDER BY v.text LIMIT ?", (i, KINDS[name], n)).fetchall()}
            out["objects_all"] = it["used_obj"]
            return out


FILTERS = ("path", "name", "id", "ability", "fqn", "npc", "appearance", "animation", *KINDS, "use", "only", "status", "kind", "uses", "by")
ABILITY_FILTERS = ("name", "fqn", "id", "class", "discipline", "npc", "effect", "appearance", "animation", "use", "only")
