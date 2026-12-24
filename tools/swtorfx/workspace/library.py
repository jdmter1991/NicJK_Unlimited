"""The user's own collections of effects and saved views, as small files in library/. What is removed goes to a folder "removed" beside it, and
so does the collection before when something is taken out of it. A name that is there is only written again when the request says so.

A collection, "format": "swfx-collection", holds effects (key and path belong together, or the file is refused) and abilities with the effects
they had when it was saved. A whole class, a discipline or a search is turned into such items once; the words that made it stay in "note".
"""

from __future__ import annotations

import itertools
import json
import os
import re
import shutil
import tempfile
import threading
import time
from contextlib import closing
from typing import Iterable, List, Tuple

from .. import tor
from . import RESERVED, Refused

NAME = re.compile(r"[a-z][a-z0-9_]{0,47}\Z")
ALIAS = re.compile(r"[a-z0-9][a-z0-9_]{0,62}\Z")
KEY = re.compile(r"[0-9a-f]{16}\Z")
MOST = 2000
VIEW = re.compile(r"#[^\x00-\x20\"<>]{0,2000}\Z")
LOCK = threading.RLock()                        # around each reading, changing and writing: requests come at the same time


def text(v, most: int, what: str) -> str:
    if not isinstance(v, str):
        raise Refused(f"{what} is not a text", 400, "bad-item")
    return re.sub(r"[\x00-\x1f\x7f]+", " ", v).strip()[:most]


def name_ok(v) -> str:
    if not isinstance(v, str) or not NAME.match(v):
        raise Refused("a name begins with a letter and has a to z, 0 to 9 and _, up to 48 characters", 400, "bad-name")
    if RESERVED.match(v):
        raise Refused(f"Windows keeps the name '{v}' for itself: take another one", 400, "bad-name")
    return v


def put_file(folder: str, name: str, data: str, keep: bool):
    """Writes a file of the library as a whole or not at all. keep: a copy of the one that it replaces goes to "removed"."""
    file, part = os.path.join(folder, name), ""
    try:
        os.makedirs(folder, exist_ok=True)
        h, part = tempfile.mkstemp(".part", name + ".", folder)
        with open(h, "wb") as f:
            f.write(data.encode("utf-8", "replace"))
        if keep and os.path.exists(file):
            shutil.copyfile(file, _removed(folder, name))
        os.replace(part, file)
    except OSError as e:
        if part and os.path.exists(part):
            os.remove(part)
        raise Refused(f"{name} cannot be written: {e.strerror}", 503, "not-written") from None


def take_away(folder: str, name: str) -> str:
    """Moves a file of the library to "removed"; its name there."""
    try:
        to = _removed(folder, name)
        os.replace(os.path.join(folder, name), to)
    except OSError as e:
        raise Refused(f"{name} cannot be removed: {e.strerror}", 503, "not-written") from None
    return os.path.basename(to)


def _removed(folder: str, name: str) -> str:
    """A free name in the folder "removed" beside a file."""
    os.makedirs(os.path.join(folder, "removed"), exist_ok=True)
    stem, dot, ending = name.partition(".")
    stamp = f"{stem}_{time.strftime('%Y%m%d_%H%M%S')}"
    names = (f"{stamp}{f'_{n}' if n else ''}{dot}{ending}" for n in itertools.count())
    return next(p for p in (os.path.join(folder, "removed", x) for x in names) if not os.path.exists(p))


class Library:
    def __init__(self, config, cat):
        self.config, self.catalog = config, cat

    def _folder(self, kind: str) -> str:
        return os.path.join(self.config.library, kind)

    def _write(self, kind: str, name: str, o: dict, keep: bool = False):
        put_file(self._folder(kind), name + ".json", json.dumps(o, ensure_ascii=False, indent=1), keep)

    def _remove(self, kind: str, name: str) -> dict:
        folder = self._folder(kind)
        with LOCK:
            if not os.path.exists(os.path.join(folder, name + ".json")):
                raise Refused(f"there is no '{name}'", 404, "not-found")
            return {"removed": name, "kept": f"library/{kind}/removed/{take_away(folder, name + '.json')}"}

    def _all(self, kind: str) -> Iterable[Tuple[str, dict]]:
        folder = self._folder(kind)
        for n in sorted(os.listdir(folder)) if os.path.isdir(folder) else ():
            if n.endswith(".json") and NAME.match(n[:-5]):
                try:
                    with LOCK, open(os.path.join(folder, n), encoding="utf-8") as f:
                        o = json.load(f)
                except (OSError, ValueError) as e:
                    o = {"error": f"the file cannot be read ({type(e).__name__})"}
                yield n[:-5], o if isinstance(o, dict) else {"error": "the file holds something else"}

    # ---- what a choice means ----
    def choose(self, sources: List[dict]) -> List[dict]:
        """The items of a choice: {"effect": key}, {"ability": number}, {"search": words, "kind"}, {"abilities": words} or {"collection": name}."""
        out: List[dict] = []
        cat = self.catalog
        with closing(cat.open()) as db:
            for s in sources:
                if not isinstance(s, dict):
                    raise Refused("a choice is an object", 400, "bad-item")
                if "effect" in s:
                    out.append(self._effect(db, s["effect"], s.get("alias", ""), s.get("note", "")))
                elif "ability" in s:
                    out.append(self._ability(db, s["ability"], s.get("note", "")))
                elif "search" in s:
                    ids, m, _ = cat.find(db, text(s["search"], 1000, "search"), "fxspec")
                    if len(ids) > MOST:
                        raise Refused(f"{len(ids)} effects fit this search, {MOST} is the most", 400, "too-many")
                    out += [self._effect(db, m.key[i]) for i in ids.tolist()]
                elif "abilities" in s:
                    ids = cat.find_abilities(db, text(s["abilities"], 1000, "abilities")).tolist()
                    if len(ids) > MOST:
                        raise Refused(f"{len(ids)} abilities fit this search, {MOST} is the most", 400, "too-many")
                    for step in range(0, len(ids), 500):
                        part = ids[step:step + 500]
                        numbers = [r[0] for r in db.execute(f"SELECT id FROM ability WHERE n IN ({','.join('?' * len(part))}) ORDER BY fqn", part)]
                        out += [self._ability(db, n) for n in numbers]
                elif "collection" in s:
                    out += self.read(name_ok(s["collection"]))["items"]
                else:
                    raise Refused("a choice names an effect, an ability, a search, abilities or a collection", 400, "bad-item")
        seen, kept = set(), []
        for it in out:
            k = it.get("key") or it["id"]
            if k not in seen:
                seen.add(k)
                kept.append(it)
        return kept

    def _effect(self, db, key, alias="", note="") -> dict:
        if not isinstance(key, str) or not KEY.match(key):
            raise Refused("an effect is given by its key", 400, "bad-item")
        it = self.catalog.item(db, key)
        if it["kind"] != "fxspec":
            raise Refused("only effects can be collected: a particle comes with the effects that start it", 400, "a-particle")
        if alias and not (isinstance(alias, str) and ALIAS.match(alias)):
            raise Refused("a short name has a to z, 0 to 9 and _, up to 63 characters", 400, "bad-alias")
        return {"type": "effect", "path": it["path"] or "", "key": key, "sha256": it["sha256"], "alias": alias or "", "note": text(note, 500, "note")}

    def _ability(self, db, number, note="") -> dict:
        if not isinstance(number, str) or not re.fullmatch(r"[0-9]{1,20}", number):
            raise Refused("an ability is given by its number", 400, "bad-item")
        r = db.execute("SELECT n, fqn, name FROM ability WHERE id=?", (number,)).fetchone()
        if r is None:
            raise Refused(f"there is no ability {number} in the catalogue", 404, "no-ability")
        return {"type": "ability", "id": number, "fqn": r[1], "name": r[2], "effects": [k for k, _ in self.catalog.effects_of(db, [r[0]])], "note": text(note, 500, "note")}

    # ---- collections ----
    def collections(self) -> List[dict]:
        out = []
        for name, o in self._all("collections"):
            items = o.get("items") if isinstance(o.get("items"), list) else []
            keys = {k for it in items if isinstance(it, dict) for k in (it.get("effects") or [it.get("key")])}
            out.append({"name": name, "title": str(o.get("title") or name), "items": len(items), "effects": len(keys - {None}), "changed": o.get("changed", ""), "error": o.get("error", "")})
        return out

    def write(self, body: dict) -> dict:
        """{"name", "title", "note", "items": [a choice, ...]} makes a new one. In one that is there "add": true puts them behind what it has,
        "replace": true takes them in place of it."""
        with LOCK:
            return self._change(body)

    def _change(self, body: dict) -> dict:
        name = name_ok(body.get("name"))
        choice = body.get("items")
        if not isinstance(choice, list) or len(choice) > MOST:
            raise Refused(f"items is a list of up to {MOST}", 400, "bad-item")
        file = os.path.join(self._folder("collections"), name + ".json")
        old = self.read(name) if os.path.exists(file) else None
        there = body.get("add") is True or body.get("replace") is True
        if there and not old:
            raise Refused(f"there is no collection '{name}' any more", 404, "not-found")
        if old and not there:
            raise Refused(f"there is a collection \"{old['title']}\" ({name}) already: take another title", 409, "exists")
        items = self.choose(choice)
        if body.get("add") is True and old:
            have = {it.get("key") or it["id"] for it in old["items"]}
            items = old["items"] + [it for it in items if (it.get("key") or it["id"]) not in have]
        if len(items) > MOST:
            raise Refused(f"a collection holds up to {MOST} items, these are {len(items)}", 400, "too-many")
        names = [it["alias"] for it in items if it.get("alias")]
        if len(names) != len(set(names)):
            raise Refused("two effects have the same short name", 400, "bad-alias")
        given = lambda k, most: text(body[k], most, k) if k in body else (old or {}).get(k, "")
        o = {"format": "swfx-collection", "version": 1, "id": name, "title": given("title", 120) or name, "note": given("note", 2000), "build": self.catalog._meta("build") or "",
             "changed": time.strftime("%Y-%m-%d %H:%M"), "items": [{k: v for k, v in it.items() if k not in ("state", "sha_now")} for it in items]}
        same = lambda all_: {it.get("key") or it["id"] for it in all_}
        self._write("collections", name, o, bool(old) and not same(old["items"]) <= same(items))
        return self.read(name)

    def read(self, name: str) -> dict:
        """A collection; each effect with "state": same, changed (the game has another file now) or gone."""
        name = name_ok(name)
        try:
            with LOCK, open(os.path.join(self._folder("collections"), name + ".json"), encoding="utf-8") as f:
                o = json.load(f)
        except OSError:
            raise Refused(f"there is no collection '{name}'", 404, "not-found") from None
        except ValueError as e:
            raise Refused(f"the collection '{name}' cannot be read: {e}", 409, "bad-collection") from None
        wrong = self._wrong(o)
        if wrong:
            raise Refused(f"the collection '{name}' cannot be used: {wrong}", 409, "bad-collection")
        with closing(self.catalog.open()) as db:
            for it in o["items"]:
                if it["type"] == "effect":
                    r = db.execute("SELECT sha256 FROM item WHERE key=?", (it["key"],)).fetchone()
                    it["state"] = "gone" if r is None else "same" if r[0] == it.get("sha256") else "changed"
                else:
                    r = db.execute("SELECT n FROM ability WHERE id=?", (it["id"],)).fetchone()
                    it["state"] = "gone" if r is None else "same" if {k for k, _ in self.catalog.effects_of(db, [r[0]])} == set(it["effects"]) else "changed"
        return o

    @staticmethod
    def _wrong(o) -> str:
        if not isinstance(o, dict) or o.get("format") != "swfx-collection" or o.get("version") != 1:
            return "it is not a collection of version 1"
        items = o.get("items")
        if not isinstance(items, list) or len(items) > MOST:
            return f"items is not a list of up to {MOST}"
        for i, it in enumerate(items):
            if not isinstance(it, dict) or it.get("type") not in ("effect", "ability"):
                return f"item {i + 1} is neither an effect nor an ability"
            if it["type"] == "effect":
                if not isinstance(it.get("key"), str) or not KEY.match(it["key"]) or not isinstance(it.get("path"), str):
                    return f"item {i + 1} has no key"
                if it["path"] and "%016x" % tor.key(it["path"]) != it["key"]:
                    return f"item {i + 1}: the key does not belong to {it['path']}"
                if it.get("alias") and not (isinstance(it["alias"], str) and ALIAS.match(it["alias"])):
                    return f"item {i + 1}: this short name cannot be used"
            elif not isinstance(it.get("id"), str) or not re.fullmatch(r"[0-9]{1,20}", it["id"]) or not isinstance(it.get("effects"), list) or \
                    not all(isinstance(k, str) and KEY.match(k) for k in it["effects"]):
                return f"item {i + 1} is no ability"
        return ""

    def remove(self, name: str) -> dict:
        return self._remove("collections", name_ok(name))

    # ---- views ----
    def views(self) -> List[dict]:
        return [{"name": n, "title": str(o.get("title") or n), "address": o["address"], "changed": o.get("changed", "")}
                for n, o in self._all("views") if o.get("format") == "swfx-view" and isinstance(o.get("address"), str) and VIEW.match(o["address"])]

    def write_view(self, body: dict) -> dict:
        name = name_ok(body.get("name"))
        address = body.get("address")
        if not isinstance(address, str) or not VIEW.match(address):
            raise Refused("a view is the part of the page's address from the # on", 400, "bad-view")
        o = {"format": "swfx-view", "version": 1, "id": name, "title": text(body.get("title", name), 120, "title") or name, "address": address, "changed": time.strftime("%Y-%m-%d %H:%M")}
        with LOCK:
            if os.path.exists(os.path.join(self._folder("views"), name + ".json")):
                raise Refused(f"there is a view with this name ({name}) already: take another title, or remove that one first", 409, "exists")
            self._write("views", name, o)
        return o

    def remove_view(self, name: str) -> dict:
        return self._remove("views", name_ok(name))
