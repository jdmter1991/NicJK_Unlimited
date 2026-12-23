"""One effect or particle, explained: its parts, its raw fields, the files it needs with what is wrong with them, and who names it."""

from __future__ import annotations

from collections import Counter
from contextlib import closing
from typing import Dict, List, Optional

from .. import corpus, fxspec, graph, nodexml, prt, resolve, tor, vpath
from . import Refused, catalog

MAX_ROWS = 20000
LEVELS = {"missing-file": "error", "damaged": "error", "value-not-read": "warning", "drew-nothing": "warning", "over-a-limit": "warning", "not-played": "warning",
          "unknown-kind": "warning", "nested-field": "info", "letter-case": "info", "repeated-field": "warning", "bad-time": "warning"}
TEXTS = {"missing-file": "a file that is not in the archives", "damaged": "the file cannot be read", "value-not-read": "the engine could not read a value",
         "drew-nothing": "nothing was seen", "over-a-limit": "a limit of the engine was passed", "not-played": "a part that the engine does not play",
         "unknown-kind": "the resolver cannot tell what this field names", "nested-field": "a field with fields inside: it is not compiled",
         "letter-case": "a name in other letters than the part it means", "bad-time": "not a time", "unknown-event": "an event that is not known",
         "bad-parameter-table": "conditions that do not fit together", "unknown-list": "a list of parts that is not known",
         "repeated-field": "the field is there twice: the first one counts"}
KIND = {"prt": "particle", "fxspec": "effect", "dds": "texture", "gr2": "model"}


def _stem(path: str) -> str:
    return path.rpartition("/")[2].rpartition(".")[0]


class Effects:
    def __init__(self, config, cat: catalog.Catalog):
        self.config, self.catalog = config, cat
        self.loose = catalog.loose_files(config)

    def reader(self):
        """key -> bytes or None, and what has to be closed after it."""
        index = corpus.Index(self.config.need("index"))

        def read(key: str) -> Optional[bytes]:
            d = index.by_key(key)
            if d is None and key in self.loose:
                try:
                    with open(self.loose[key].file, "rb") as f:
                        d = f.read()
                except OSError:
                    return None
            return d
        return read, closing(index.db)

    def data(self, key: str) -> bytes:
        read, end = self.reader()
        with end:
            d = read(key)
        if d is None:
            raise Refused("the index does not hold the bytes of this file (corpus build --keep)", 404, "no-bytes")
        return d

    # ---- the first page ----
    def describe(self, key: str) -> dict:
        cat = self.catalog
        with closing(cat.open()) as db:
            it = cat.item(db, key)
            out = {k: it[k] for k in ("key", "kind", "path", "size", "sha256", "display", "archive", "used_fx", "used_abl", "used_obj", "used_map", "use", "sure", "support")}
            out["build"] = db.execute("SELECT value FROM meta WHERE name='build'").fetchone()[0]
            out["uses"] = cat.reasons(db, it)
            known = cat.problems(db, it["id"])
        out["other_name"] = bool(it["path"] and it["display"] and _stem(it["display"].lower() + ("." if it["kind"] == "fxspec" else "")) != _stem(it["path"]))
        if self.catalog.run_is_old():
            for p in known:
                if p["code"] in ("drew-nothing", "over-a-limit"):
                    p["value"] += "; swfx_tool has been built again since, so this may be over"
        out["warnings"] = [dict(p, level=LEVELS.get(p["code"], "info"), text=TEXTS.get(p["code"], p["code"])) for p in known]
        out["nodes"], out["conditions"], out["doc"], out["settings"] = [], [], "", []
        d = self.data(key)
        try:
            if it["kind"] == "fxspec":
                self._spec(out, fxspec.FxSpec(d, it["path"] or ""))
            else:
                p = prt.Prt(d, it["path"] or "")
                out["settings"] = [[k, v.strip()] for k, v in p.settings if v.strip()]
        except nodexml.FormatError as e:
            if not any(w["code"] == "damaged" for w in out["warnings"]):
                out["warnings"].insert(0, {"code": "damaged", "node": -1, "field": "", "value": str(e), "level": "error", "text": TEXTS["damaged"]})
        order = {"error": 0, "warning": 1, "info": 2}
        out["warnings"].sort(key=lambda w: order[w["level"]])
        return out

    @staticmethod
    def _spec(out: dict, fx: fxspec.FxSpec):
        g = graph.build(fx)
        out["doc"] = g.doc
        for i, n in enumerate(g.nodes):
            v = lambda f: n.value(f) or ""
            word, ids = n.ref("_fxAttachTo")
            when = lambda w: {"event": w.event, "delay": w.delay / fxspec.TICKS, "by": list(w.nodes)}
            row = {"n": i, "kind": n.kind, "name": n.name, "owner": list(n.owner), "attach": word if not ids else "", "attach_to": list(ids), "bone": v("_fxAttachBone"),
                   "start": when(n.start), "stop": when(n.stop), "how": v("_fxHowToStop"), "resource": v("_fxResourceName"), "order": v("_fxDrawOrder"),
                   "why": catalog.unplayed(n.kind, v("_fxResourceName"))}
            if n.timer != "NEVERFIRE":
                row["timer"] = [n.timer, n.rate / fxspec.TICKS]
            if n.timeout:
                row["timeout"] = n.timeout / fxspec.TICKS
            out["nodes"].append(row)
            out["conditions"] += [{"n": i, "name": k, "value": x, "off": n.params_off, "sets": x if k.startswith("@") else ""} for k, x in n.params]
        same = {(w["code"], w["node"], w["field"], w["value"]) for w in out["warnings"]}
        out["warnings"] += [{"code": p.code, "node": p.node, "field": p.field, "value": p.value, "level": LEVELS.get(p.code, "warning"), "text": TEXTS.get(p.code, p.code)}
                            for p in g.problems if tuple(p) not in same]
        seen = Counter()
        for x in fx.diagnostics():
            if x.code in ("no-identity-key", "display-name-differs"):
                continue
            seen[x.code] += 1
            if seen[x.code] <= 5:
                out["warnings"].append({"code": x.code, "node": -1, "field": x.where, "value": x.value, "level": x.level, "text": x.text})
        for w in out["warnings"]:
            if seen[w["code"]] > 5 and "more" not in w:
                w["more"] = seen[w["code"]] - 5
                seen[w["code"]] = 0

    # ---- its fields ----
    def raw(self, key: str, as_text: bool) -> dict:
        d = self.data(key)
        try:
            fx = fxspec.FxSpec(d) if corpus.kind_of(d) == "fxspec" else None
        except nodexml.FormatError:
            as_text = True
        if as_text:
            enc = nodexml.sniff(d)
            return {"text": d[len(enc.bom):].decode(enc.codec, "replace") if corpus.kind_of(d) == "fxspec" else d.decode("latin-1")}
        rows: List[list] = []
        if fx is None:
            p = prt.Prt(d)
            rows = [[0, k, v] for k, v in p.header.items()] + [[0, k, v] for k, v in p.settings] + [[0, "", s] for s in p.unknown]
            return {"rows": rows}

        def put(n: nodexml.Node, depth: int):
            count = 0
            for k in n.kids:
                if len(rows) >= MAX_ROWS:
                    return
                name = k.name if k.tag == "f" else f"[{count}] {k.raw('_fxName') or ''}".strip() if k.tag == "e" else k.tag
                count += k.tag == "e"
                rows.append([depth, name, "" if k.kids else k.text])
                put(k, depth + 1)
        put(fx.node, 0)
        return {"rows": rows, "cut": len(rows) >= MAX_ROWS}

    def compiled(self, key: str) -> dict:
        d = self.data(key)
        if corpus.kind_of(d) != "fxspec":
            raise Refused("a particle has no compiled form: it is packed as it is", 400, "not-an-effect")
        with closing(self.catalog.open()) as db:
            path = self.catalog.item(db, key)["path"] or ""
        try:
            return {"text": graph.to_text(graph.build(fxspec.FxSpec(d, path))).decode("utf-8")}
        except nodexml.FormatError as e:
            raise Refused(str(e), 422, "damaged") from None

    # ---- the files it needs ----
    def tree(self, key: str) -> dict:
        """The files in the order of a tree. Each stands once with its own files; named again it is a short row that says where it stands."""
        cat = self.catalog
        rows: List[dict] = []
        number: Dict[str, int] = {}
        chain: List[str] = []
        read, end = self.reader()
        with closing(cat.open()) as db, end:
            top = cat.item(db, key)

            def put(up, depth, state, kind, path="", key="", links=(), why="", **more):
                field, original, rule = links[0] if links else ("", "", "")
                rows.append({"n": len(rows), "up": up, "depth": depth, "state": state, "kind": kind, "path": path, "key": key, "field": field, "original": original,
                             "rule": rule, "times": len(links), "why": why, **more})
                return len(rows) - 1

            def file(key: str, path: str, kind: str, up: Optional[int], depth: int, links: list):
                if key in chain:
                    return put(up, depth, "loop", kind, path, key, links, "it starts itself further down", see=number[key])
                if key in number:
                    return put(up, depth, "again", kind, path, key, links, see=number[key])
                d = read(key)
                if d is None:
                    return put(up, depth, "missing", kind, path, key, links, "not in the archives", chain=[rows[number[k]]["path"] or k for k in chain] + [path])
                if len(rows) >= resolve.MAX_FILES or depth >= resolve.MAX_CHAIN:
                    return put(up, depth, "cut", kind, path, key, links, "not followed: too many files")
                me = number[key] = put(up, depth, "rule" if links and links[0][2] in ("bare-particle", "fxspec-relative") else "found", kind, path, key, links, size=len(d))
                try:
                    parsed = fxspec.FxSpec(d, path) if corpus.kind_of(d) == "fxspec" else prt.Prt(d, path)
                    by: Dict[tuple, list] = {}
                    for field, original, ref in resolve.links_of(parsed):
                        by.setdefault((ref.path, ref.rule) if ref else (None, original), []).append((field, original, ref.rule if ref else ""))
                except (nodexml.FormatError, vpath.PathError) as e:
                    rows[me].update(state="damaged", why=str(e))
                    return
                chain.append(key)
                for (target, rule), links in by.items():
                    if target is None and links[0][0].split("[")[0] in resolve.SOUND_LISTS:
                        put(me, depth + 1, "unsupported", "sound", links[0][1], links=links, why=catalog.unplayed("sound", links[0][1]))
                    elif target is None:
                        put(me, depth + 1, "unknown", "?", links[0][1], links=links, why="the resolver cannot tell what this names")
                    elif rule == "engine":
                        put(me, depth + 1, "engine", "engine", target, links=links, why="built into the game")
                    elif rule == "sound-event":
                        why = catalog.unplayed("sound", links[0][1])
                        put(me, depth + 1, "unsupported" if why else "event", "sound", links[0][1], links=links, why=why)
                    else:
                        ext = target.rpartition(".")[2]
                        k = "%016x" % tor.key(target)
                        if ext in ("prt", "fxspec"):
                            file(k, target, ext, me, depth + 1, links)
                            continue
                        seen = found.get(target) if target in found else found.setdefault(target, cat.found(db, [target]).get(target))
                        kind = KIND.get(ext, ext)
                        why = "no part that the engine plays" if kind not in ("texture", "model") else ""
                        state = "unsupported" if why else "missing" if seen == 0 else "found" if seen else "unasked"
                        more = {"chain": [rows[number[c]]["path"] or c for c in chain] + [target]} if state == "missing" else {}
                        put(me, depth + 1, state, kind, target, k, links, why or {"missing": "not in the archives", "unasked": "not asked: no archives"}.get(state, ""), **more)
                chain.pop()
            found: Dict[str, Optional[int]] = {}
            file(top["key"], top["path"] or "", top["kind"], None, 0, [])
        for r in rows:
            r["kind"] = KIND.get(r["kind"], r["kind"])
        states = Counter(r["state"] for r in rows)
        return {"rows": rows, "states": states, "files": len(number), "bytes": sum(r.get("size", 0) for r in rows)}
