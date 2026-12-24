"""An index of every effect file in the installed archives, independent of ability records.

    python -m swtorfx.corpus build --assets <Assets> --out <index.sqlite> [--names <names.txt>] [--jobs 2] [--keep]

Files without a known path are indexed too, by their 64-bit key. Links are kept both ways (table link, indexed on the
target), so "who uses this particle" is one query.
"""

from __future__ import annotations

import argparse
import hashlib
import os
import sqlite3
import time
from concurrent.futures import ProcessPoolExecutor, as_completed

import numpy as np

from . import fxspec, nodexml, prt, resolve, tor, vpath

SCHEMA = """
CREATE TABLE meta(k TEXT PRIMARY KEY, v TEXT);
CREATE TABLE file(key TEXT PRIMARY KEY, path TEXT, archive TEXT, kind TEXT, size INT, sha256 TEXT, error TEXT);
CREATE TABLE spec(key TEXT PRIMARY KEY, display TEXT, spec_key TEXT, spec_name TEXT, node_id TEXT, encoding TEXT,
                  same_bytes INT, master TEXT, script TEXT, ngroups INT);
CREATE TABLE part(key TEXT, list TEXT, idx INT, name TEXT, owner TEXT, attach TEXT, bone TEXT, start TEXT, stop TEXT,
                  when_start TEXT, when_stop TEXT, how_stop TEXT, resource TEXT);
CREATE TABLE prt(key TEXT PRIMARY KEY, type TEXT, name TEXT, same_bytes INT, unknown INT);
CREATE TABLE link(key TEXT, field TEXT, original TEXT, target TEXT, target_key TEXT, rule TEXT, found INT);
CREATE TABLE diag(key TEXT, code TEXT, place TEXT, value TEXT);
CREATE TABLE value(scope TEXT, field TEXT, value TEXT, n INT, example TEXT);
CREATE TABLE blob(key TEXT PRIMARY KEY, method INT, data BLOB) WITHOUT ROWID;
"""
INDEXES = """
CREATE INDEX file_path ON file(path); CREATE INDEX file_sha ON file(sha256); CREATE INDEX spec_display ON spec(display);
CREATE INDEX spec_master ON spec(master); CREATE INDEX part_key ON part(key); CREATE INDEX part_name ON part(name);
CREATE INDEX part_bone ON part(bone); CREATE INDEX link_key ON link(key); CREATE INDEX link_target ON link(target_key);
CREATE INDEX value_field ON value(scope, field);
"""
WARM_MAX = 2 << 30
_FILES = {}


def _hx(k: int) -> str:
    return f"{k:016x}"


class Index:
    """The kept files of an index, read by path or key."""

    def __init__(self, path: str):
        self.db = sqlite3.connect(f"file:{path}?mode=ro", uri=True)

    def by_key(self, k: str):
        r = self.db.execute("SELECT method, data FROM blob WHERE key=?", (k,)).fetchone()
        return None if r is None else (tor.unpack(r[1]) if r[0] else r[1])

    def read(self, path: str):
        return self.by_key(_hx(tor.key(path)))

    def users(self, path: str) -> list:
        """(key, path, field) of every file that names this one."""
        return self.db.execute("""SELECT l.key, f.path, l.field FROM link l JOIN file f ON f.key=l.key
                                  WHERE l.target_key=?""", (_hx(tor.key(path)),)).fetchall()


def kind_of(d: bytes) -> str:
    h = d[:400]
    if b"_\0F\0x\0S\0p\0e\0c" in h or b"_FxSpec" in h:
        return "fxspec"
    if b"[SETTINGS]" in h and b"Particle Specification" in h:
        return "prt"
    return ""


def _work(assets: str, slots: list, names: dict, deadline: float, keep: bool):
    out = dict(file=[], spec=[], part=[], prt=[], link=[], diag=[], blob=[], value={})

    def note(scope, field, value, k):
        v = out["value"].setdefault((scope, field, value[:400]), [0, k])
        v[0] += 1

    done = 0
    for s in slots:
        if time.time() > deadline:
            break
        done += 1
        k = _hx(s.key)
        try:
            f = _FILES.get(s.archive)
            if f is None:
                f = _FILES[s.archive] = open(os.path.join(assets, s.archive), "rb")
            d = tor.read_slot(f, s, kind_of)
        except Exception as e:
            out["file"].append((k, names.get(k), s.archive, "unreadable", 0, "", str(e)))
            continue
        if d is None:
            continue
        kind = kind_of(d)
        path, err = names.get(k), None
        if keep:
            z = tor.pack(d)
            out["blob"].append((k, 1, z) if len(z) < len(d) else (k, 0, d))
        try:
            if kind == "fxspec":
                got = fx = fxspec.FxSpec(d, path or "")
                out["spec"].append((k, fx.display_name, fx.spec_key, fx.spec_name, fx.node_id, repr(fx.encoding),
                                    int(fx.to_bytes() == d), fx.master.name if fx.master else None,
                                    fx.master.control_script if fx.master else None, len(fx.groups)))
                for f in fx.node.fields():
                    if not f.kids:
                        note("spec", f.name, f.text if f.name not in ("DisplayDescription",) else "", k)
                for f in (fx.master.node.fields() if fx.master else ()):
                    if not f.kids:
                        note("_fxMasterGroup", f.name, f.text, k)
                for name, items in fx.lists.items():
                    for it in items:
                        for f in it.node.fields():
                            note(name, f.name, "<nested>" if f.kids else f.text, k)
                        out["part"].append((k, name, it.index, it.name, it.owner, it.attach_to, it.attach_bone,
                                            it.start_ref, it.stop_ref, it.when_start, it.when_stop, it.how_stop,
                                            it.resource))
                out["diag"] += [(k, g.code, g.where, g.value) for g in fx.diagnostics()
                                if g.code not in ("no-identity-key", "display-name-differs")]
            else:
                got = p = prt.Prt(d, path or "")
                for name, v in p.settings:
                    if name not in ("Name", "Folder"):
                        note("prt:" + p.type, name, v, k)
                out["prt"].append((k, p.type, p.text("Name"), int(p.to_bytes() == d), len(p.unknown)))
            for field, original, ref in resolve.links_of(got):
                out["link"].append((k, field, original, ref.path if ref else None, None, ref.rule if ref else "unknown"))
        except (nodexml.FormatError, vpath.PathError) as e:
            err = f"{type(e).__name__}: {e}"
        out["file"].append((k, path, s.archive, kind, len(d), hashlib.sha256(d).hexdigest(), err))
    return done, out


def build(assets: str, out: str, names_file: str = "", jobs: int = 2, match: str = "art_fx", cap: float = 45.0,
          limit: int = 0, warm: bool = False, keep: bool = False) -> dict:
    t0 = time.time()
    log = lambda m: print(f"[{time.time() - t0:6.1f}s] {m}", flush=True)
    a = tor.Archives(assets)
    log(f"{len(a.keys)} archive entries")
    names = {}
    if names_file:
        with open(names_file, encoding="utf-8", errors="replace") as f:
            for ln in f:
                k, _, p = ln.rstrip("\n").partition("\t")
                if p.endswith((".prt", ".fxspec")):
                    names[f"{int(k, 16):016x}"] = p
    pick = np.isin(a.archive, [i for i, n in enumerate(a.names) if match in n]) & (a.rows["size"] < nodexml.MAX_BYTES)
    rows = np.nonzero(pick)[0]
    rows = rows[np.argsort(a.rows["offset"][rows], kind="stable")]
    if limit:
        rows = rows[:: max(1, len(rows) // limit)]
    slots = [a.slot(r) for r in rows.tolist()]
    chunks = [slots[i:i + 800] for i in range(0, len(slots), 800)]
    tmp = out + ".new"
    for p in (tmp,):
        if os.path.exists(p):
            os.remove(p)
    # one read from front to back puts the archives in the system's cache; the workers' small reads then cost no seeks
    for n in sorted({s.archive for s in slots}):
        path = os.path.join(assets, n)
        if warm and os.path.getsize(path) <= WARM_MAX:
            with open(path, "rb", buffering=0) as f:
                while f.read(16 << 20):
                    pass
    if warm:
        log("archives read")
    db = sqlite3.connect(tmp)
    db.executescript("PRAGMA synchronous=OFF; PRAGMA journal_mode=MEMORY;")      # (rebuildable: replaced when whole)
    db.executescript("BEGIN;" + SCHEMA + "COMMIT;")
    done = 0
    values: dict = {}
    with ProcessPoolExecutor(jobs) as ex:
        fs = []
        for c in chunks:
            ks = {_hx(s.key) for s in c}
            fs.append(ex.submit(_work, assets, c, {k: names[k] for k in ks if k in names}, time.time() + cap, keep))
        for f in as_completed(fs):
            n, got = f.result()
            done += n
            if done // 10000 != (done - n) // 10000:
                log(f"{done} files")
            db.executemany("INSERT OR IGNORE INTO file VALUES(?,?,?,?,?,?,?)", got["file"])
            db.executemany("INSERT OR IGNORE INTO spec VALUES(?,?,?,?,?,?,?,?,?,?)", got["spec"])
            db.executemany("INSERT INTO part VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?)", got["part"])
            db.executemany("INSERT OR IGNORE INTO prt VALUES(?,?,?,?,?)", got["prt"])
            db.executemany("INSERT INTO diag VALUES(?,?,?,?)", got["diag"])
            db.executemany("INSERT OR IGNORE INTO blob VALUES(?,?,?)", got["blob"])
            for k, (n_, eg) in got["value"].items():
                v = values.setdefault(k, [0, eg])
                v[0] += n_
            ln = got["link"]
            tk = tor.keys([x[3] or "/" for x in ln]) if ln else []
            has = a.has(tk) if ln else []
            db.executemany("INSERT INTO link VALUES(?,?,?,?,?,?,?)",
                           [(x[0], x[1], x[2], x[3], _hx(int(tk[i])) if x[3] else None, x[5],
                             int(has[i]) if x[3] else None) for i, x in enumerate(ln)])
    log(f"scanned {done} of {len(slots)}")
    db.executemany("INSERT INTO value VALUES(?,?,?,?,?)", ((a_, b_, c_, n_, eg) for (a_, b_, c_), (n_, eg) in values.items()))
    db.commit()
    db.executescript("BEGIN;" + INDEXES + "COMMIT;")
    log("indexed")
    # a referenced path names its file: fill in paths no name list knew
    known = db.execute("""SELECT DISTINCT l.target, f.key FROM file f JOIN link l ON l.target_key = f.key
                          WHERE f.path IS NULL AND l.target IS NOT NULL""").fetchall()
    db.executemany("UPDATE file SET path=? WHERE key=? AND path IS NULL", known)
    log(f"{len(known)} paths found through links")
    info = dict(build=a.build(), archives=match, files=len(rows), scanned=done, duplicates=len(a.duplicates()),
                seconds=round(time.time() - t0, 1))
    db.executemany("INSERT INTO meta VALUES(?,?)", [(k, str(v)) for k, v in info.items()])
    db.commit()
    db.close()
    os.replace(tmp, out)
    return info


def relink(db_path: str, assets: str) -> int:
    """Make the particle files' links again from the kept files (after a change of resolve.PRT_LINKS)."""
    a = tor.Archives(assets)
    db = sqlite3.connect(db_path)
    # The journal stays on disk: a stopped run must leave the old links, not half of the new ones.
    db.executescript("PRAGMA synchronous=OFF; PRAGMA journal_mode=DELETE;")
    rows = []
    # In the order of the blob table: one pass from front to back, which matters on a hard disk.
    for k, m, d in db.execute("SELECT b.key, b.method, b.data FROM blob b CROSS JOIN prt p ON p.key = b.key"):
        for field, original, ref in resolve.links_of(prt.Prt(tor.unpack(d) if m else d)):
            rows.append((k, field, original, ref.path, ref.rule))
    tk = tor.keys([r[3] for r in rows])
    has = a.has(tk)
    db.execute("DELETE FROM link WHERE key IN (SELECT key FROM prt)")
    db.executemany("INSERT INTO link VALUES(?,?,?,?,?,?,?)",
                   [(k, f, o, t, _hx(int(tk[i])), r, int(has[i])) for i, (k, f, o, t, r) in enumerate(rows)])
    known = db.execute("""SELECT DISTINCT l.target, f.key FROM file f JOIN link l ON l.target_key = f.key
                          WHERE f.path IS NULL AND l.target IS NOT NULL""").fetchall()
    db.executemany("UPDATE file SET path=? WHERE key=? AND path IS NULL", known)
    db.commit()
    print(f"{len(rows)} links, {int((~has).sum())} not in the archives, {len(known)} more paths")
    return len(rows)


def main():
    ap = argparse.ArgumentParser(prog="swtorfx.corpus")
    sub = ap.add_subparsers(dest="cmd", required=True)
    b = sub.add_parser("build")
    b.add_argument("--assets", required=True)
    b.add_argument("--out", required=True)
    b.add_argument("--names", default="")
    b.add_argument("--jobs", type=int, default=2)
    b.add_argument("--match", default="art_fx", help="part of the archive names to scan")
    b.add_argument("--cap", type=float, default=45.0, help="seconds; files not reached are counted, never hidden")
    b.add_argument("--limit", type=int, default=0, help="only about this many files, evenly spread (a timing sample)")
    b.add_argument("--warm", action="store_true", help="read the archives front to back first (needs free memory)")
    b.add_argument("--keep", action="store_true",
                   help="keep the effect files in the index (private: game data), so that later steps need no archive")
    r = sub.add_parser("relink")
    r.add_argument("--db", required=True)
    r.add_argument("--assets", required=True)
    a = ap.parse_args()
    if a.cmd == "relink":
        relink(a.db, a.assets)
        return
    info = build(a.assets, a.out, a.names, a.jobs, a.match, a.cap, a.limit, a.warm, a.keep)
    print(info)
    if info["scanned"] < info["files"]:
        print(f"INCOMPLETE: {info['files'] - info['scanned']} files not reached")


if __name__ == "__main__":
    main()
