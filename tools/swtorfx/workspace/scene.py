"""An effect in motion, for the view of the page: swfx_tool runs it with the engine's own code and says for every moment what is drawn, and this
module adds what that is made of: pictures, models and sounds. Everything is computed; nothing here plays a game."""

from __future__ import annotations

import base64
import gzip
import hashlib
import io
import json
import os
import re
import subprocess
import tempfile
import threading
import time
from contextlib import closing
from typing import Callable, Dict, List, NamedTuple, Optional, Tuple

from .. import corpus, fxspec, graph, model, nodexml, pack, prt, resolve, sound, tor, vpath
from . import Refused, catalog

FORMAT = 2                                  # of what is kept; another one makes everything anew
MOST = 96 << 20                             # bytes of one run
KEEP = 512 << 20                            # bytes of all runs together
AT_ONCE = threading.Semaphore(2)
SECONDS = 90                                # one run may take so long
HIDDEN = {"creationflags": subprocess.CREATE_NO_WINDOW | subprocess.BELOW_NORMAL_PRIORITY_CLASS} if os.name == "nt" else {}
BAD_NUMBER = re.compile(rb"-?\b(?:nan(?:\([a-z]+\)|\b)|inf\b)")
WORD = r"[A-Za-z0-9_]{1,40}"

# A plain figure of 1.9 m, in the units of the game (10 m): x to its left, y up, it looks along z. The numbers are rounded and ours.
BODY = {"pelvis": (0, .100, 0), "vfx_chest": (0, .148, .008), "vfx_aim01": (0, .152, .012), "vfx_neck": (0, .165, 0), "vfx_head": (0, .180, 0), "head": (0, .178, 0),
        "vfx_shoulder_left": (.018, .158, 0), "vfx_elbow_left": (.028, .132, -.002), "vfx_hand_left": (.034, .102, .006),
        "vfx_hip_left": (.010, .098, 0), "vfx_knee_left": (.011, .052, .003), "vfx_foot_left": (.012, .006, .004),
        "vfx_shoulder_right": (-.018, .158, 0), "vfx_elbow_right": (-.028, .132, -.002), "vfx_hand_right": (-.034, .102, .006),
        "vfx_hip_right": (-.010, .098, 0), "vfx_knee_right": (-.011, .052, .003), "vfx_foot_right": (-.012, .006, .004),
        "fc_eye_left": (.003, .181, .009), "fc_eye_right": (-.003, .181, .009), "vfx_jetpack_back": (0, .148, -.014), "nameplate": (0, .205, 0), "camera": (0, .205, 0),
        "socket_saber_right": (-.014, .098, .004), "socket_saber_left": (.014, .098, .004), "vfx_belt_back_left": (.006, .100, -.008), "vfx_belt_back_right": (-.006, .100, -.008)}
OUT = {"left": {"vfx_elbow_left": (.024, .143, .022), "vfx_hand_left": (.016, .150, .046)}, "right": {"vfx_elbow_right": (-.024, .143, .022), "vfx_hand_right": (-.016, .150, .046)}}
POSES = {"stand": (), "left": ("left",), "right": ("right",), "both": ("left", "right")}
GROUND = ("root", "fxroot", "vfx_groundbone", "master", "bip01", "bip_01", "vfx_root", "grannyrootbone")
LIKE = {"righthand": "vfx_hand_right", "rightwrist": "vfx_hand_right", "rightweapon": "vfx_hand_right", "fx_saber": "vfx_hand_right", "fx_saber_01": "vfx_hand_right", "fx_saber01": "vfx_hand_right",
        "lefthand": "vfx_hand_left", "leftwrist": "vfx_hand_left", "leftweapon": "vfx_hand_left", "fx_saber_02": "vfx_hand_left", "fx_saber02": "vfx_hand_left",
        "chest": "vfx_chest", "chest1": "vfx_chest", "chest2": "vfx_chest", "fx_chest": "vfx_chest", "leftelbow": "vfx_elbow_left", "rightelbow": "vfx_elbow_right",
        "leftshoulder": "vfx_shoulder_left", "rightshoulder": "vfx_shoulder_right", "leftknee": "vfx_knee_left", "rightknee": "vfx_knee_right", "lefthip": "vfx_hip_left",
        "righthip": "vfx_hip_right", "leftankle": "vfx_foot_left", "rightankle": "vfx_foot_right", "neck": "vfx_neck", "neck1": "vfx_neck", "rootspine": "pelvis", "fx_clash": "vfx_aim01"}

# a particle alone: an effect with one part that starts it and never stops it by itself
ALONE = """swfx 2 1
src "{name}" {sha} {size}
id "particle" "0" "" "0"
n master "particle"
s ONFXSTART 0
x ONFXSTOP 0
n group "particle"
s ONFXSTART 0 0
x ONFXSTOP 0 0
t 0 NEVERFIRE 100000000
n emitter "particle"
o 1
s ONFXSTART 0 1
x ONFXSTOP 0 1
r _fxAttachTo CASTER
r _fxStartLoc DEFAULT
r _fxTargetName -
f _fxResourceName "{path}"
"""


def figure(pose: str) -> Dict[str, Tuple[float, float, float]]:
    out = dict(BODY)
    for side in POSES[pose]:
        out.update(OUT[side])
    return out


class Raw(NamedTuple):
    """An answer that is not made into JSON."""
    data: bytes
    kind: str
    packed: bool = False


class Request(NamedTuple):
    seconds: float = 4
    fps: int = 30
    stop: float = 2
    distance: float = 1
    height: float = 0
    seed: int = 1
    pose: str = "stand"
    sides: str = "ct"                       # who stands in for the effect's caster and for its target: c or t
    carry: str = ""                         # "<bone>:<bone of the target>:<units a second>": the way of a projectile that has none of its own
    params: Tuple[Tuple[str, str], ...] = ()

    @staticmethod
    def of(q: dict) -> "Request":
        def number(name, low, high, form=r"-?[0-9]{1,4}(\.[0-9]{1,4})?"):
            v = q.get(name, "")
            if not v:
                return Request._field_defaults[name]
            if not re.fullmatch(form, v, re.A) or not low <= float(v) <= high:
                raise Refused(f"{name} is a number from {low:g} to {high:g}")
            return float(v)
        pose, carry, given = q.get("pose", "") or "stand", q.get("carry", ""), []
        if pose not in POSES:
            raise Refused(f"the pose is one of {', '.join(POSES)}")
        sides = q.get("sides", "") or "ct"
        if sides not in ("ct", "cc", "tt", "tc"):
            raise Refused("the sides are ct, cc, tt or tc")
        if carry:
            m = re.fullmatch(rf"({WORD}):({WORD}):([0-9]{{1,3}}(?:\.[0-9]{{1,3}})?)", carry, re.A)
            if not m or not float(m[3]) > 0:
                raise Refused("a way is written bone:bone:speed")
        for line in filter(None, q.get("params", "").split("\n")):
            name, eq, value = line.partition("=")
            if not eq or not re.fullmatch(r"@?[A-Z0-9_]{1,63}", name, re.A) or len(value) > 256 or not value.isprintable() or not value.isascii():
                raise Refused("a parameter is written NAME=value, the name in capital letters")
            given.append((name, value))
        if len(given) > 32:
            raise Refused("more than 32 parameters")
        return Request(number("seconds", 0.1, 60), int(number("fps", 5, 60, "[0-9]{1,2}")), number("stop", 0, 60), number("distance", 0.02, 20), number("height", -5, 5),
                       int(number("seed", 1, 999999, "[0-9]{1,6}")), pose, sides, carry, tuple(given))

    def words(self) -> List[str]:
        bones = figure(self.pose)
        rows = [*bones.items(), *((a, bones[b]) for a, b in LIKE.items()), *((a, (0, 0, 0)) for a in GROUND)]
        return [f"seconds={self.seconds:g}", f"step={1 / self.fps:.9f}", f"stop={self.stop:g}", f"distance={self.distance:g}", f"height={self.height:g}", f"seed={self.seed}", f"sides={self.sides}",
                *(f"bone={n}:{x:g},{y:g},{z:g}" for n, (x, y, z) in rows), *([f"carry={self.carry}"] if self.carry else []), *(f"{k}={v}" for k, v in self.params)]


def _write(path: str, data: bytes):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    f, part = tempfile.mkstemp(dir=os.path.dirname(path), suffix=".part")
    try:
        with os.fdopen(f, "wb") as out:
            out.write(data)
        os.replace(part, path)
    except OSError:
        if os.path.exists(part):
            os.remove(part)
        if not os.path.exists(path):        # (another thread may have written the same)
            raise


class Scenes:
    def __init__(self, config, cat: catalog.Catalog, effects):
        self.config, self.catalog, self.effects = config, cat, effects
        self.room = os.path.join(config.cache, "view")
        self.lock, self.slow, self.listens = threading.Lock(), threading.Lock(), threading.Lock()
        self._archives: Optional[tor.Archives] = None
        self._sounds: Optional[sound.Sounds] = None

    def _file(self, *names: str) -> str:
        return os.path.join(self.room, *names)

    def archives(self) -> tor.Archives:
        assets = self.config.need("assets")
        with self.lock:
            if self._archives is None:
                self._archives = tor.Archives(assets)
            return self._archives

    # ---- a run ----
    def _files(self, key: str) -> Tuple[str, dict, str]:
        """Writes the effect and what it starts where swfx_tool finds them. Gives the first file, what is drawn with, and a sum over all of it."""
        folder = self._file("files", "swtorfx")
        os.makedirs(folder, exist_ok=True)
        with closing(self.catalog.open()) as db:
            path = self.catalog.item(db, key)["path"] or ""
        out: dict = {"materials": {}, "textures": {}, "models": {}, "notes": [], "blade_trails": 0}
        total = hashlib.sha256()

        def material(m: Optional[pack.Material]):
            if m is None or m.key in out["materials"]:
                return
            if m.src not in pack.SRC or m.dst not in pack.DST:
                return out["notes"].append(f"{m.texture}: blend {m.src}/{m.dst} is not possible in the game")
            out["materials"][m.key] = [m.image, m.src, m.dst]
            out["textures"][m.image] = m.texture
            self._remember("pictures", m.image, {"texture": m.texture, "hue": m.hue})

        def shape(name: str):
            try:
                p = vpath.with_ext(name, ".gr2").path if name.strip() else ""
            except vpath.PathError as e:
                return out["notes"].append(str(e))
            if p:
                k = "%016x" % tor.key(p)
                out["models"][k] = p
                self._remember("models", k, {"path": p})

        read, end = self.effects.reader()

        def keep(name: str, d: bytes):
            total.update(name.encode() + hashlib.sha256(d).digest())
            file = os.path.join(folder, name)
            try:
                with open(file, "rb") as f:
                    if f.read() == d:
                        return
            except OSError:
                pass
            _write(file, d)

        with end:
            data = read(key)
            if data is None:
                raise Refused("the index does not hold the bytes of this file (corpus build --keep)", 404, "no-bytes")
            kind = corpus.kind_of(data)
            top = path or f"/workspace/{key}.{'prt' if kind == 'prt' else 'fxspec'}"
            c = resolve.closure(top, data, lambda p: read("%016x" % tor.key(p)) if p.endswith((".prt", ".fxspec")) else None)
            out["notes"] += [f"missing {p}" for p in c.missing if p.endswith((".prt", ".fxspec"))] + [f"{p}: {why}" for p, why in c.bad.items()]
            for p, f in c.files.items():
                d = data if p == top else read("%016x" % tor.key(p))
                k = "%016x" % tor.key(p)
                if f.kind == "prt":
                    one = prt.Prt(d, p)
                    keep(k + ".prt", d)
                    material(pack.of_particle(one))
                    material(pack.of_ribbon(one))
                    if one.type == "GRANNY":
                        shape(one.text("GrannyFileName"))
                elif f.kind == "fxspec" and p not in c.bad:
                    try:
                        g = graph.build(fxspec.FxSpec(d, p))
                    except nodexml.FormatError as e:
                        out["notes"].append(f"{p}: {e}")
                        continue
                    out["blade_trails"] += pack.no_blade_trails(g)
                    keep(k + ".swfx", graph.to_text(g))
                    for n in g.nodes:
                        if n.kind == "zap":
                            material(pack.of_zap(n))
                        elif n.kind == "projector":
                            for m in pack.of_projector(n):
                                material(m)
                        elif n.kind == "model":
                            shape(n.value("_fxResourceName") or "")
        k = "%016x" % tor.key(top)
        if kind == "prt":
            keep(k + "_alone.swfx", ALONE.format(name=f"/workspace/{key}.fxspec", sha=hashlib.sha256(data).hexdigest(), size=len(data), path=top).encode("latin-1", "replace"))
            k += "_alone"
        first = os.path.join(folder, k + ".swfx")
        if not os.path.isfile(first):
            raise Refused("the effect cannot be read: " + "; ".join(out["notes"][:3]), 422, "damaged")
        return first, out, total.hexdigest()

    def _remember(self, what: str, name: str, o: dict):
        file = self._file(what, name + ".json")
        if not os.path.exists(file):
            _write(file, json.dumps(o).encode())

    def run(self, key: str, r: Request) -> Raw:
        """The run as lines of JSON: what it is made of, one line a moment, and its end."""
        tool = self.config.need("tool")
        with self.lock:
            first, made, total = self._files(key)
        s = os.stat(tool)
        name = hashlib.sha256(json.dumps([FORMAT, key, r, total, s.st_size, s.st_mtime_ns]).encode()).hexdigest()[:32]
        file = self._file("runs", name + ".gz")
        try:
            with open(file, "rb") as f:
                data = f.read()
            os.utime(file)
            return Raw(data, "application/x-ndjson; charset=utf-8", True)
        except OSError:
            pass
        with AT_ONCE:
            lines, cut = self._draw([tool, "draw", first, f"files={self._file('files')}", "all=3", *r.words()])
        head = json.loads(lines[0])
        head.update(made, figure={k: v for k, v in figure(r.pose).items()}, request=r._asdict(), key=key)
        lines[0] = json.dumps(head).encode()
        if cut:
            lines.append(json.dumps({"end": 1, "cut": cut, "done": 0, "dropped": 0, "most": 0, "sounds": [], "trace": [], "asked": [], "problems": []}).encode())
        out = io.BytesIO()
        with gzip.GzipFile(fileobj=out, mode="wb", compresslevel=1, mtime=0) as z:
            z.write(b"\n".join(lines))
        _write(file, out.getvalue())
        self._tidy()
        return Raw(out.getvalue(), "application/x-ndjson; charset=utf-8", True)

    def _draw(self, command: List[str]) -> Tuple[List[bytes], str]:
        cut, size, lines = "", 0, []
        with tempfile.TemporaryFile() as errors:
            try:
                p = subprocess.Popen(command, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=errors, **HIDDEN)
            except OSError as e:
                raise Refused(f"swfx_tool does not start ({e.strerror})", 503, "tool") from None
            late = threading.Timer(SECONDS, p.kill)
            late.start()
            begin = time.monotonic()
            try:
                for line in p.stdout:
                    size += len(line)
                    if size > MOST:
                        cut = f"the run was stopped at {MOST >> 20} MB"
                        p.kill()
                        break
                    if line.endswith((b"}\n", b"}\r\n")):               # (not half a line of one that was killed)
                        lines.append(BAD_NUMBER.sub(b"0", line.rstrip()) if b"nan" in line or b"inf" in line else line.rstrip())
            finally:
                late.cancel()
                p.stdout.close()
                code = p.wait()
            if code and not cut and time.monotonic() - begin >= SECONDS:
                cut = f"the run was stopped after {SECONDS} s"
            if code and not cut or not lines:
                errors.seek(0)
                why = errors.read(500).decode("latin-1").strip()
                if "usage" in why or code == 2:
                    why = "it is older than this workspace, build it again. " + why[:100]
                raise Refused(f"swfx_tool failed ({code}): {why}", 500, "tool")
        try:
            if json.loads(lines[0]).get("scene") != 1:
                raise ValueError
        except ValueError:
            raise Refused("swfx_tool is older than this workspace: build it again (docs/swtorfx_workspace.md)", 503, "tool") from None
        return lines, cut

    def _tidy(self):
        folder = self._file("runs")
        rows = []
        with os.scandir(folder) as d:
            for e in d:
                try:
                    if e.name.endswith(".gz"):
                        s = e.stat()
                        rows.append((s.st_mtime, s.st_size, e.path))
                except OSError:
                    pass
        left = sum(r[1] for r in rows) - KEEP
        for _, size, path in sorted(rows):
            if left <= 0:
                break
            try:
                os.remove(path)
                left -= size
            except OSError:
                pass

    # ---- what it is made of ----
    def _known(self, what: str, name: str) -> dict:
        try:
            with open(self._file(what, name + ".json"), encoding="utf-8") as f:
                return json.load(f)
        except (OSError, ValueError):
            raise Refused("no run has asked for this yet", 404, "not-found") from None

    def _made(self, file: str, make: Callable[[], bytes], one=None) -> bytes:
        """What is kept, or it is made now. One at a time: two would only wait for the same disk."""
        for again in (False, True):
            try:
                with open(file, "rb") as f:
                    return f.read()
            except OSError:
                if again:
                    raise
            with one or self.slow:
                if not os.path.exists(file):
                    _write(file, make())
        raise AssertionError

    def picture(self, image: str) -> Raw:
        file = self._file("pictures", image + ".png")

        def make() -> bytes:
            o = self._known("pictures", image)
            d = self.archives().read(o["texture"])
            if d is None:
                raise Refused(f"{o['texture']} is not in the archives", 404, "missing")
            try:
                return pack.bake(d, o["hue"])[0]
            except (ValueError, OSError, NotImplementedError) as e:
                raise Refused(f"{o['texture']}: {e}", 422, "damaged") from None
        return Raw(self._made(file, make), "image/png")

    def model(self, key: str) -> Raw:
        def make() -> bytes:
            path = self._known("models", key)["path"]
            files, shaders, notes = model.convert(path, self.archives().read, pack.text_key)
            data = b""
            for n, d in files.items():
                if n.endswith(".png"):
                    _write(self._file("pictures", os.path.basename(n)), d)
                else:
                    data = d
            looks = {}
            for n, text in shaders.items():
                m = re.search(r"map swtorfx/t/([0-9a-f]{16})\.png.*?blendFunc (\S+) (\S+)", text, re.S)
                if m and not n.endswith("_w"):
                    looks[n] = [m[1], m[2], m[3], "depthWrite" in text, "alphaFunc" in text]
            return json.dumps({"path": path, "data": base64.b64encode(data).decode(), "looks": looks, "notes": notes}).encode()
        return Raw(self._made(self._file("models", key + ".done"), make), "application/json; charset=utf-8")

    def sound(self, event: str) -> Raw:
        def make() -> bytes:
            arch, studio = self.archives(), self.config.need("durasteel")
            if self._sounds is None:
                try:
                    self._sounds = sound.of_game(arch, studio)
                except (OSError, ImportError) as e:
                    raise Refused(f"no sounds: {e}", 503, "switched-off") from None
            files, note = sound.files(self._sounds, event)
            wavs = [d for n, d in sorted(files.items()) if n.endswith(".wav")]
            if not wavs:
                raise Refused(note or "no sound in the game's banks", 404, "missing")
            return wavs[0]
        return Raw(self._made(self._file("sounds", sound.file_key(event) + ".wav"), make, self.listens), "audio/wav")
