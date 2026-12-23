"""One package from a choice of effects, made by swtorfx.pack in a process of its own, and a check that opens the finished package again.

python -m swtorfx.workspace.export <request.json> is that process; the page starts it, the memory it needs is given back at its end, and it ends
when its standard input is closed. A package holds data of the game: it is for the user's own PC and stays in library/exports.
"""

from __future__ import annotations

import glob
import hashlib
import io
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import time
import zipfile
from contextlib import closing, contextmanager
from typing import Callable, Dict, List, Optional, Set, Tuple

from PIL import Image

from .. import nodexml, pack, sound, tor, vpath
from . import FORMAT, Refused, catalog, config as config_, jobs, library

MANY = 200
ALIASES, ALIAS_FILE = 512, 65536 - 1            # what the game reads of ext_data/swtorfx.cfg (cg_swtorfx.c)
RUN_SECONDS = 600                               # for the test run of all effects together


# ---- in the server ----
def kept(config) -> List[dict]:
    """The packages in library/exports."""
    folder = os.path.join(config.library, "exports")
    out = []
    for n in sorted(os.listdir(folder)) if os.path.isdir(folder) else ():
        try:
            with open(os.path.join(folder, n, n + ".manifest.json"), encoding="utf-8") as f:
                m = json.load(f)
            out.append({"name": n, "made": m["made"], "effects": m["counts"]["effects"], "size": m["package"]["size"], "file": f"library/exports/{n}/{n}.pk3", "missing": len(m["missing"])})
        except (OSError, ValueError, KeyError, TypeError):
            continue
    return out


def plan(config, cat: catalog.Catalog, lib: library.Library, body: dict) -> dict:
    """What a request means: {"name", "effects": [[path, alias, file or ""]], "sums": {key: SHA-256 of an effect, also of one that they start}, ...}.
    Refuses what cannot be packed before a job is made."""
    name = library.name_ok(body.get("name"))
    config.need("assets")
    choice = body.get("items")
    if not isinstance(choice, list) or not choice or len(choice) > library.MOST:
        raise Refused("items is a list of what to pack", 400, "bad-item")
    items = lib.choose(choice)
    alias = {it["key"]: it["alias"] for it in items if it.get("alias")} if body.get("aliases", True) is True else {}
    keys = list(dict.fromkeys(k for it in items for k in ([it["key"]] if it["type"] == "effect" else it["effects"])))
    loose = catalog.loose_files(config)
    effects, left = [], []
    with closing(cat.open()) as db:
        for k in keys:
            r = db.execute("SELECT path, archive, kind FROM item WHERE key=?", (k,)).fetchone()
            if r is None or not r[0] or r[2] != "fxspec":
                left.append({"key": k, "why": "not in the catalogue any more" if r is None else "its path is not known, and the packer needs one" if not r[0] else "a particle"})
            else:
                effects.append([r[0], alias.get(k, ""), loose[k].file if r[1] == "loose" and k in loose else ""])
        for it in items:
            if it["type"] == "ability":
                left += [{"key": "", "path": p, "why": f"{it['fqn']} names it, the archives do not have it"} for p in cat.gone_of(db, it["id"])]
        sums = cat.sums_of(db, keys)
    if not effects:
        raise Refused("there is no effect in this choice that could be packed", 400, "nothing")
    if len(effects) > MANY and body.get("many") is not True:
        raise Refused(f"these are {len(effects)} effects, which takes long and much memory: confirm it", 409, "many")
    if len(alias) > ALIASES or sum(len(a) + len(p) + 4 for p, a, _ in effects if a) > ALIAS_FILE:
        raise Refused(f"the game reads {ALIASES} short names, these are {len(alias)}", 400, "bad-alias")
    return {"name": name, "effects": effects, "sums": sums, "left_out": left, "sounds": body.get("sounds", True) is True, "source": body.get("source") is True,
            "items": [{k: v for k, v in it.items() if k in ("type", "key", "path", "id", "fqn", "alias")} for it in items]}


def run(config, cat: catalog.Catalog, request: dict, job: jobs.Job) -> dict:
    name = request["name"]
    out = os.path.join(config.library, "exports", name)
    os.makedirs(os.path.dirname(out), exist_ok=True)
    if os.path.isdir(out):
        with in_use(name):
            os.replace(out, out)                    # (Windows refuses this while a file in it is open: better said now than after the work)
    for left in glob.glob(os.path.join(glob.escape(config.cache), "export*")):
        shutil.rmtree(left, ignore_errors=True)     # of a workspace that was ended hard
    room = tempfile.mkdtemp(prefix="export_", dir=config.cache)
    try:
        pack_in(room, config, cat, request, job)
        job.progress("putting it into the library", 0.99)
        put_in_place(os.path.join(room, "done"), out, name)
    finally:
        shutil.rmtree(room, ignore_errors=True)
    with open(os.path.join(out, name + ".manifest.json"), encoding="utf-8") as f:
        m = json.load(f)
    return {"name": name, "folder": f"library/exports/{name}", "file": f"library/exports/{name}/{name}.pk3", "sha256": m["package"]["sha256"], "size": m["package"]["size"],
            **{k: m[k] for k in ("counts", "missing", "notes", "left_out", "checked")}}


@contextmanager
def in_use(name: str):
    try:
        yield
    except OSError as e:
        raise Refused(f"the package '{name}' cannot be put into the library ({e.strerror}). Is the one that is there open in another program? Close it and try again, or take another name",
                      409, "in-use") from None


def put_in_place(done: str, out: str, name: str):
    """The finished package into the library; the one before stays as <name>.old, or where it was when this fails."""
    old, before = out + ".old", os.path.isdir(out)
    with in_use(name):
        if before:
            if os.path.isdir(old):
                shutil.rmtree(old)
            os.replace(out, old)
        try:
            os.replace(done, out)
        except OSError:
            if before:
                os.replace(old, out)
            raise


def pack_in(room: str, config, cat: catalog.Catalog, request: dict, job: jobs.Job):
    """Runs the packer; what it makes is in the folder "done" of room."""
    studio = config.path("durasteel") if request["sounds"] else ""
    ask = {**request, "assets": config.need("assets"), "studio": studio, "tool": config.path("tool"), "room": room, "out": os.path.join(room, "done"), "index_build": cat._meta("build") or "",
           "commit": commit()}
    os.mkdir(ask["out"])
    file = os.path.join(room, "request.json")
    with open(file, "w", encoding="utf-8") as f:
        json.dump(ask, f)
    last: List[str] = []

    def line(s: str):
        m = re.match(r"PART ([0-9.]+) (.*)", s)
        if m:
            job.text, job.part = m[2], float(m[1])
        elif s.strip():
            last.append(s.strip())
            del last[:-20]
    env = {**os.environ, "PYTHONPATH": os.path.dirname(os.path.dirname(config_.HERE)), "PYTHONIOENCODING": "utf-8", "PYTHONDONTWRITEBYTECODE": "1"}
    code = job.run([sys.executable, "-m", "swtorfx.workspace.export", file], room, env, 3600, line)
    if code:
        why = next((s[8:] for s in last if s.startswith("REFUSED ")), "")
        if not why:
            print("\n".join(last), file=sys.stderr)
        raise Refused(why or "the packer failed; the console of the workspace has the details", 500, "export")


def commit() -> str:
    try:
        return subprocess.run(["git", "rev-parse", "HEAD"], cwd=config_.REPOSITORY, stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=60, creationflags=jobs.LOW).stdout.strip()
    except (OSError, subprocess.TimeoutExpired):
        return ""


# ---- the check ----
def names_of(files: Dict[str, bytes], name: str) -> Tuple[Dict[str, Set[str]], List[str]]:
    """What the files of a package name: {file: names}, and what is wrong with the files themselves."""
    wants: Dict[str, Set[str]] = {}
    wrong: List[str] = []
    allowed = re.compile(r"swtorfx/(?:[a-z]/)?[\w.-]+|shaders/swtorfx_" + re.escape(name) + r"\.shader|ext_data/swtorfx\.cfg", re.A)
    head = f"swtorfx/{name}.json"
    for n, d in files.items():
        if not allowed.fullmatch(n):
            wrong.append(f"{n} does not belong into a package")
        low = n.rpartition(".")[2]
        if low == "png":
            try:
                with Image.open(io.BytesIO(d)) as im:
                    im.verify()
            except Exception as e:
                wrong.append(f"{n} is no whole picture ({type(e).__name__})")
        elif low == "shader":
            t = d.decode("latin-1")
            wants[n] = set(re.findall(r"^\s*map\s+(swtorfx/\S+)", t, re.M))
        elif low == "snd":
            wants[n] = {ln.split()[1] for ln in d.decode("latin-1").splitlines() if ln.startswith("file ")}
        elif low == "wav" and d[:4] != b"RIFF":
            wrong.append(f"{n} is no WAV")
        elif low == "index":
            wants[n] = {f"swtorfx/{ln.split()[0]}.swfx" for ln in d.decode("latin-1").splitlines() if ln.strip()}
        elif low == "cfg":
            wants[n] = {"swtorfx/%016x.swfx" % tor.key(p) for p in re.findall(r'^\S+ "([^"]*)"$', d.decode("latin-1"), re.M)}
    if head not in files:
        return wants, wrong + [f"{head} is missing"]
    o = json.loads(files[head])
    wants[head] = set(o["files"]) | {f"swtorfx/{e['key']}.swfx" for e in o["effects"].values()} | {f"swtorfx/t/{pack.Material(**m).image}.png" for m in o["materials"].values()} | \
        {"swtorfx/%016x.swmdl" % tor.key(p) for p, there in o["models"].items() if there}
    extra = set(files) - set(o["files"]) - {head}
    return wants, wrong + [f"{n} is not in the list of {head}" for n in sorted(extra)]


def check(files: Dict[str, bytes], name: str) -> List[str]:
    """Everything that is wrong with the files of a package, [] when each file it names is there."""
    wants, wrong = names_of(files, name)
    return wrong + [f"{n} names {w}, which is not there" for n, names in sorted(wants.items()) for w in sorted(names) if w not in files]


def drawn(tool: str, folder: str, key: str, seconds: float) -> Tuple[Set[str], List[str]]:
    """The shaders, models and pictures that an effect really uses in a run of swfx_tool, and what that said."""
    out: Set[str] = set()
    said = ""
    p = subprocess.Popen([tool, "draw", os.path.join(folder, "swtorfx", key + ".swfx"), f"files={folder}", "all=2"], stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                         creationflags=jobs.LOW)
    late = threading.Timer(seconds, p.kill)
    late.start()
    try:
        for ln in p.stdout:
            try:
                o = json.loads(ln)
            except ValueError:
                said = said or ln.decode("utf-8", "replace").strip()[:300]
                continue
            for part in ("sprites", "strips", "ribbons"):
                out |= {"swtorfx/m/" + x[0] for x in o.get(part, ()) if x[0]}
            out |= {f"swtorfx/{x[0]}.swmdl" for x in o.get("meshes", ())}
            out |= {f % layer["image"] for s in o.get("shines", ()) for layer in s["layers"] if layer["image"] for f in ("swtorfx/t/%s.png", "swtorfx/g/%s.grid")}
        p.wait()
        stopped = not late.is_alive()
    finally:
        late.cancel()
        p.stdout.close()
        p.wait()
    if stopped:
        return out, ["the test run was stopped: it took too long"]
    return out, [said or f"the test run ended with {p.returncode}"] if p.returncode else []


# ---- in a process of its own ----
def say(part: float, text: str):
    print(f"PART {part:.3f} {text}", flush=True)


def end_with_parent():
    """Ends this process when its standard input is closed: then the workspace has gone, and nobody would take the package."""
    def wait():
        try:
            while os.read(0, 4096):
                pass
        except OSError:
            pass
        os._exit(1)
    threading.Thread(target=wait, daemon=True).start()


def sha256_of(file: str) -> str:
    with open(file, "rb") as f:
        return hashlib.sha256(f.read()).hexdigest()


def code_sum(files: List[str]) -> str:
    """One hash over the names and texts of programs. Lines end in git's way, so that a checkout does not change it."""
    h = hashlib.sha256()
    for file in files:
        with open(file, "rb") as f:
            h.update(f"{os.path.basename(file)} ".encode() + hashlib.sha256(f.read().replace(b"\r\n", b"\n")).digest())
    return h.hexdigest()


def files_of(request: dict, read: Callable[[str], Optional[bytes]], build: str, sounds=None) -> Tuple[Dict[str, bytes], pack.Pack]:
    p = pack.Pack(read, request["name"], request["source"], sounds)
    n = len(request["effects"])
    for i, (path, alias, disk) in enumerate(request["effects"]):
        say(0.1 + 0.6 * i / n, f"packing {i + 1} of {n}: {path}")
        try:
            data = None
            if disk:
                with open(disk, "rb") as f:
                    data = f.read()
            p.add(path, alias, data)
        except (nodexml.FormatError, vpath.PathError, OSError) as e:
            p.note(f"left out: {path}: {e}")
            p.aliases.pop(alias, None)
    files = p.finish(build)
    if not p.aliases:
        # the game reads only one such file: an empty one would hide the short names of another package
        del files["ext_data/swtorfx.cfg"]
        o = json.loads(files[f"swtorfx/{p.name}.json"])
        o["files"].remove("ext_data/swtorfx.cfg")
        files[f"swtorfx/{p.name}.json"] = json.dumps(o, indent=1).encode()
    return files, p


def make(request: dict, read: Callable[[str], Optional[bytes]], build: str, sounds=None) -> dict:
    """The package, checked, and its manifest in request["out"]; request["room"] is for what is needed on the way."""
    name, out = request["name"], request["out"]
    files, p = files_of(request, read, build, sounds)
    if not p.effects:
        raise Refused("none of the effects could be packed: " + "; ".join(p.notes[:3]))
    say(0.7, f"writing {len(files)} files")
    folder = os.path.join(request["room"], "folder")
    pack.write(folder, files)
    wrong = check(files, name)
    if wrong:
        raise Refused(f"the package is not whole: {wrong[0]}" + (f", and {len(wrong) - 1} more" if len(wrong) > 1 else ""))
    notes, ran, unshown = [n for n in p.notes if "(no --studio)" not in n], 0, {}
    if sounds is None:
        notes.append("without sounds: " + ("Durasteel Studio, which reads them, is not named in workspace.json or not complete" if request["sounds"] else "they were not asked for"))
    if request["index_build"] and request["index_build"] != build:
        notes.append(f"the installed game (build {build}) is not the one of the catalogue (build {request['index_build']}): what is packed is what is installed")
    notes += [f"{k}: the catalogue knows another version of this file than the one that is packed" for k, e in p.effects.items() if request["sums"].get(e["key"]) not in (None, "", e["sha256"])]
    roots, tool = [(k, e["key"]) for k, e in p.effects.items() if e["root"]], ""
    if request["tool"]:
        shaders = set(re.findall(r"^(swtorfx/\S+)$", files[f"shaders/swtorfx_{name}.shader"].decode(), re.M))
        end = time.monotonic() + RUN_SECONDS
        for i, (path, key) in enumerate(roots):
            say(0.72 + 0.15 * i / len(roots), f"trying {i + 1} of {len(roots)}: {path}")
            if time.monotonic() > end:
                notes.append(f"{len(roots) - i} effects were not tried: the test run has {RUN_SECONDS} s")
                break
            try:
                tool = tool or sha256_of(request["tool"])
                got, said = drawn(request["tool"], folder, key, 60)
            except OSError as e:
                notes.append(f"{'the' if ran == i == 0 else f'{len(roots) - i} of the'} effects were not tried: swfx_tool does not start ({e.strerror})")
                break
            ran += not said
            notes += [f"{path}: {s}" for s in said]
            for w in sorted(got - shaders - set(files)):
                unshown.setdefault(w, []).append(path)
    else:
        notes.append("the effects were not tried: swfx_tool is not named in workspace.json")
    say(0.88, "writing the package")
    pk3 = os.path.join(out, name + ".pk3")
    pack.write(pk3, files)
    say(0.94, "opening it again")
    with zipfile.ZipFile(pk3) as z:
        bad = z.testzip()
        there = {n: z.read(n) for n in z.namelist()}
    if bad or len(there) != len(files) or any(hashlib.sha256(there.get(n, b"")).digest() != hashlib.sha256(d).digest() for n, d in files.items()):
        raise Refused(f"the written package differs from what was packed ({bad or 'its files'})")
    wrong = check(there, name)
    if wrong:
        raise Refused(f"the written package is not whole: {wrong[0]}")
    with open(pk3, "rb") as f:
        data = f.read()
    missing = [n for n in notes if re.search(r"(?:^|: )missing ", n)] + [f"nothing to draw it with: {w} (in {', '.join(ps[:3])}{' and more' if len(ps) > 3 else ''})" for w, ps in sorted(unshown.items())]
    m = {"format": "swfx-export", "version": FORMAT, "name": name, "made": time.strftime("%Y-%m-%d %H:%M"), "source_build": build, "index_build": request["index_build"], "commit": request["commit"],
         "code": code_sum([*sorted(glob.glob(os.path.join(glob.escape(os.path.dirname(pack.__file__)), "*.py"))), __file__]), "tool": tool,
         "request": {k: request[k] for k in ("items", "sounds", "source")},
         "counts": {"effects": len(roots), "with": len(p.effects) - len(roots), "materials": len(p.materials), "models": sum(p.models.values()), "sounds": sum(n.endswith(".snd") for n in files),
                    "files": len(files), "bytes": sum(map(len, files.values())), "ran": ran},
         "package": {"file": name + ".pk3", "size": len(data), "sha256": hashlib.sha256(data).hexdigest()}, "aliases": p.aliases, "effects": p.effects, "missing": missing,
         "notes": [n for n in notes if n not in missing], "left_out": request["left_out"], "files": {n: {"size": len(d), "sha256": hashlib.sha256(d).hexdigest()} for n, d in sorted(files.items())},
         "checked": True}
    with open(os.path.join(out, name + ".manifest.json"), "w", encoding="utf-8", newline="\n") as f:
        json.dump(m, f, ensure_ascii=False, indent=1)
    return m


def main(argv: List[str]) -> int:
    end_with_parent()
    with open(argv[0], encoding="utf-8") as f:
        request = json.load(f)
    say(0.01, "reading the lists of the archives")
    try:
        arch = tor.Archives(request["assets"])
        known: Dict[str, Optional[bytes]] = {}

        def read(p: str) -> Optional[bytes]:
            if p in known:
                return known[p]
            d = arch.read(p)
            if d is None or len(d) < 65536:                                          # a picture is asked for once
                known[p] = d
            return d
        sounds = None
        if request["studio"]:
            say(0.05, "reading the lists of the sounds")
            try:
                sounds = sound.of_game(arch, request["studio"])
            except FileNotFoundError as e:
                print(e)
        make(request, read, arch.build(), sounds)
    except Refused as e:
        print(f"REFUSED {e}")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
