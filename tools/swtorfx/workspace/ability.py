"""An ability: what its record says, and when its appearances show what.

The record comes from a program of the user (workspace.json, "ability_tool") as JSON. Numbers of records do not fit into a number of a page, so
every one of them is text here. A time that the record does not give is worked out and marked as not sure.
"""

from __future__ import annotations

import json
import os
import posixpath
import re
import subprocess
import threading
import time
from contextlib import closing
from typing import Dict, List, NamedTuple, Optional, Tuple

from .. import fxspec, tor
from . import Refused, jobs

SECONDS = 180
SPEAKER = "audio_ability_general_dummy"             # an effect that is nothing but one sound
SCALE = 10                  # metres in a unit of the game
# field, what it is, unit
FACTS = (("ablCastingTime", "cast", "s"), ("ablChannelingTime", "channel", "s"), ("ablCooldownTime", "cooldown", "s"), ("ablGlobalCooldownTime", "global cooldown", "s"),
         ("ablForceCost", "Force", ""), ("ablEnergyCost", "energy", ""), ("ablActionPointCost", "action points", ""), ("ablMinRange", "least range", "units"),
         ("ablMaxRange", "range", "units"), ("ablTargetRule", "target rule", ""), ("ablTargetArc", "target arc", "degrees"),
         ("ablIsLineOfSightChecked", "needs a line of sight", ""), ("ablUsesSpellPushback", "a hit delays it", ""), ("ablIsPassive", "passive", ""),
         ("ablIsHidden", "hidden", ""), ("ablIsValid", "valid", ""), ("ablCooldownTimerSpecs", "shares its cooldown with", ""))
_NOTE = re.compile(r"animation note (\d+)\b(?: \(([^)]*)\))? of the (caster|target)")
_FLIGHT = re.compile(r"projectile '(.*)' (hits|is near|times out)")


class Records:
    """Records as the user's program prints them, kept until another build of the game is installed."""

    def __init__(self, config, cat):
        self.config, self.catalog = config, cat
        self.folder = os.path.join(config.cache, "abilities")
        self.lock = threading.Lock()                # one at a time: the program needs much memory

    def read(self, number: str, again: bool = False) -> dict:
        file = os.path.join(self.folder, number + ".json")
        installed = self.catalog.installed()
        with self.lock:
            if not again and os.path.exists(file):
                try:
                    with open(file, encoding="utf-8") as f:
                        kept = json.load(f)
                    if not installed or kept.get("installed") == installed:
                        return kept
                except ValueError:
                    pass                            # (a broken file is made again)
            c = self.config.ability_command(number)
            try:
                p = subprocess.run(c["args"], cwd=c["cwd"], stdin=subprocess.DEVNULL, capture_output=True, timeout=SECONDS, creationflags=jobs.LOW)
            except subprocess.TimeoutExpired:
                raise Refused(f"the program for records did not end within {SECONDS} s", 503, "ability-tool") from None
            except OSError as e:
                raise Refused(f"the program for records does not start: {e.strerror}", 503, "ability-tool") from None
            try:
                got = json.loads(p.stdout.decode("utf-8"))
            except ValueError:
                raise Refused(f"the program for records gave no record (it ended with {p.returncode})", 503, "ability-tool") from None
            if not isinstance(got, list) or not got or not isinstance(got[0], dict) or str(got[0].get("id")) != number:
                raise Refused("there is no ability with this number", 404, "no-ability")
            got = {"read": time.strftime("%Y-%m-%d %H:%M"), "installed": installed, "record": got[0]}
            os.makedirs(self.folder, exist_ok=True)
            with open(file + ".part", "w", encoding="utf-8") as f:
                json.dump(got, f, ensure_ascii=False)
            os.replace(file + ".part", file)
            return got


def strings(o):
    """The same with every number that a page would round as text."""
    if isinstance(o, dict):
        return {k: strings(v) for k, v in o.items()}
    if isinstance(o, list):
        return [strings(v) for v in o]
    return str(o) if isinstance(o, int) and not isinstance(o, bool) and abs(o) >= 1 << 53 else o


def short(p: dict) -> str:
    return ", ".join(k if v is True else f"{k} {' '.join(map(str, v)) if isinstance(v, list) else v}" for k, v in p.items())


def number(text, default: float = 0.0) -> float:
    """7.0, "0.5 s" or nothing."""
    try:
        return float(str(text).split()[0])
    except (ValueError, IndexError):
        return default


# ---- when an appearance begins ----
class Begins:
    """From the effects of an ability: when each of its appearances is played."""

    def __init__(self, record: dict, travel: Optional[float]):
        f = record["fields"]
        self.effects = record.get("effects", [])
        self.cast, self.channel = number(f.get("ablCastingTime")), number(f.get("ablChannelingTime"))
        self.own = f.get("ablAppearanceSpec")
        self.travel = travel

    def of(self, fqn: str) -> List[dict]:
        out = []
        if self.own and self.own.lower() == fqn.lower():
            out.append({"text": "with the ability", "at": [0.0], "sure": True})
        for e in self.effects:
            subs = {d["sub"] for d in e.get("epp_details", ()) if (d.get("epp") or "").lower() == fqn.lower()}
            subs |= {s["n"] for s in e["sub"] for name, p in s["Actions"] if str(p.get("AppearanceSpec", "")).lower() == fqn.lower()}
            for n in sorted(subs):
                text, at = self.when(e, n, 0)
                if not any(o["text"] == text for o in out):
                    out.append({"text": text, "at": at, "sure": False, "effect": e["fqn"].split("/", 1)[-1], "sub": n})
        return out

    def when(self, e: dict, n: int, depth: int) -> Tuple[str, List[float]]:
        """In words and, as far as it can be worked out, in seconds from the start of the ability."""
        sub = next((s for s in e["sub"] if s["n"] == n), None)
        begin_text, begin = self.effect(e, depth)
        triggers = [t[0] for t in sub["Triggers"]] if sub else []
        if not triggers:
            return begin_text, begin
        name, end = triggers[0], number(e.get("duration_s")) or self.channel
        if name == "OnTick" and e.get("tick_s"):
            tick = number(e["tick_s"])
            times = [round(b + k * tick, 3) for b in begin[:1] for k in range(min(int(end / tick + 1e-6) + 1, 60))] if end else begin
            return f"every {tick:g} s" + (f" for {end:g} s" if end else ""), times
        if name in ("OnTravelComplete", "OnProjectileHit"):
            return "when its projectile arrives", [round(b + self.travel, 3) for b in begin] if self.travel is not None else []
        if name in ("OnPreRemove", "OnRemove", "OnExpire"):
            return "when the effect ends", [round(b + end, 3) for b in begin] if end else []
        return "on " + re.sub(r"(?<!^)([A-Z])", r" \1", name.removeprefix("On")).lower(), []

    def effect(self, e: dict, depth: int) -> Tuple[str, List[float]]:
        called = any(c[0] == "IfCalledByEffect" for s in e["sub"][:1] for c in s["Conditions"])
        if called and depth < 6:
            for other in self.effects:
                for s in other["sub"]:
                    if other is not e and any(a == "CallEffect" and p.get("EffectNumber") == e.get("number") for a, p in s["Actions"]):
                        return self.when(other, s["n"], depth + 1)
        return ("after the cast", [self.cast]) if self.cast else ("with the ability", [0.0])


# ---- the steps of an appearance ----
def _do(a: dict, cat, db) -> dict:
    p = a["params"]
    path = (a.get("fx") or {}).get("path") or ""
    row = cat_item(cat, db, path)
    pairs = p.get("DynamicData") or []
    params = [[pairs[k], pairs[k + 1]] for k in range(0, len(pairs) - 1, 2)]
    who = {"caster": p.get("fxCaster", ""), "target": p.get("fxTarget", "")}
    name = a["action"]
    said = [(k.strip().lower(), v) for k, v in params if k.strip().lower().endswith("@audio")]     # "//" before a name switches it off
    if (a.get("audio") or said) and (not path or posixpath.splitext(posixpath.basename(path))[0].lower() == SPEAKER):       # (another effect that has a sound is still seen)
        audio = [v for k, v in said if k == "@audio"] if said else a["audio"]
        delay = next((fxspec.seconds(v) for k, v in params if k.lower() == "@audiostartdelay"), None)
        return {"what": "sound", "events": [x.strip() for s in audio for x in s.split(",") if x.strip()], "delay": delay or 0.0, **who}
    if "Projectile" in name:
        return {"what": "projectile", "name": p.get("ProjectileName", ""), "path": path, **row, "from": p.get("FromBone", ""), "to": p.get("ToBone", ""), "speed": number(p.get("Speed")),
                "near": number(p.get("NearDistance")), "time": number(p.get("ConstantTime")), "way": p.get("ProjectileTrajectory", ""), "model": p.get("ModelSpec", "")}
    if path:
        return {"what": "effect", "path": path, **row, "loop": bool(p.get("IsLooping")), "params": params, **who}
    if "Anim" in name:
        clip = (a.get("anim", {}).get("timing") or [{}])[0]
        return {"what": "animation", "name": p.get("CasterAnim") or p.get("TargetAnim") or p.get("StunAnim") or "", "whose": "caster" if p.get("CasterAnim") else "target",
                "length": number(clip.get("length")), "weapons": clip.get("weapons") or [], "loops": bool(a.get("anim", {}).get("loops")), "also": max(0, len(a.get("anim", {}).get("timing") or []) - 1)}
    return {"what": "other", "name": name, "text": short(p)}


def cat_item(cat, db, path: str) -> dict:
    key = "%016x" % tor.key(path) if path.startswith("/") else None
    there = bool(key) and db.execute("SELECT 1 FROM item WHERE key=?", (key,)).fetchone() is not None
    return {"effect": key if there else None}


class Clip(NamedTuple):
    """An animation that an appearance may begin with. Which one of them it is follows from the caster's weapon or another condition."""
    name: str
    only: str                                       # that condition, "" = always
    length: float                                   # 0 = not known, or it goes on until it is stopped
    notes: Optional[List[Tuple[float, int]]]        # (seconds, number); None = not known


def _only(conditions: List[list]) -> str:
    out = []
    for name, p in conditions:
        types = p.get("WeaponTypes") if name in ("IfWeaponType", "IfNotWeaponType") else None
        out.append(f"{'any weapon but' if 'Not' in name else 'weapon'} type {', '.join(map(str, types))}" if types else f"{name} ({short(p)})" if p else name)
    return " and ".join(out)


def clips(look: dict) -> List[Clip]:
    """The caster's first animations, the usual one first: known before not known, without a condition before those that ask for something."""
    out = []
    for s in look.get("stages", []):
        rank = 2 if any(c[0] == "IfWeaponType" for c in s["conditions"]) else 1 if s["conditions"] else 0
        for a in s["do"] if s["when"] == ["start"] else ():
            if not a["params"].get("CasterAnim"):
                continue
            anim = a.get("anim") or {}
            for t in anim.get("timing") or [{}]:
                notes = [(float(n[0]), int(n[2])) for n in t["notes"]] if t.get("notes") is not None else None
                weapons = "weapon " + ", ".join(t["weapons"]) if t.get("weapons") else ""
                out.append((notes is None, rank, Clip(t.get("clip") or a["params"]["CasterAnim"], " and ".join(filter(None, (_only(s["conditions"]), weapons))),
                                                      0.0 if anim.get("loops") else number(t.get("length")), notes)))
    return [c for _, _, c in sorted(out, key=lambda x: x[:2])]


class Note(NamedTuple):
    at: Optional[float]
    clip: Optional[Clip]                            # the one with that time
    sure: bool                                      # the record says it, and it is the same with each clip
    why: str


def note(when: str, guaranteed: bool, first: List[Clip]) -> Optional[Note]:
    """When a note of the caster's animation comes, None when that is not what a stage waits for."""
    m = _NOTE.match(when)
    if not m or m[3] != "caster":
        return None
    what = f"note {m[1]}" + (f" ({m[2]})" if m[2] else "")
    if not first:
        return Note(None, None, False, f"waits for {what}, but this appearance starts no animation of the caster")
    found: List[Tuple[float, Clip, bool]] = []
    said = []
    for c in first:
        times = sorted(t for t, n in c.notes or () if n == int(m[1]))
        with_ = f" (with {c.only})" if c.only and len(first) > 1 else ""
        if times:
            found.append((times[0], c, True))
            said.append(f"in the clip {c.name}{with_} at {times[0]:g} s" + (f", again at {', '.join('%g' % x for x in times[1:4])} s" if times[1:] else ""))
        elif c.notes is None:
            said.append(f"the time in the animation {c.name}{with_} is not known")
        elif guaranteed and c.length:
            found.append((c.length, c, False))
            said.append(f"the clip {c.name}{with_} does not have it; it comes in any case, so at the clip's end, {c.length:g} s")
        else:
            said.append(f"the clip {c.name}{with_} does not have it")
    if not found:
        return Note(None, None, False, f"waits for {what}: " + "; ".join(said))
    at, c, real = found[0]
    return Note(at, c, real and len(found) == len(first) and all(x[2] and x[0] == at for x in found), f"{what} of the caster: " + "; ".join(said))


def steps(look: dict, distance: float, cat, db, problems: List[str]) -> Tuple[List[dict], float]:
    """The stages of one appearance with their times, counted from its own start, and how long it lasts."""
    stages = [dict(stage=s["stage"], when=s["when"], conditions=[[c[0], short(c[1])] for c in s["conditions"]], repeatable=bool(s["repeatable"]), guaranteed=bool(s["guaranteed"]),
                   at=None, sure=False, why="", do=[_do(a, cat, db) for a in s["do"]]) for s in look.get("stages", [])]
    first = clips(look)
    shots = {d["name"]: s["stage"] for s in reversed(stages) for d in s["do"] if d["what"] == "projectile"}
    flights: Dict[str, Tuple[float, dict]] = {}
    for _ in range(len(stages) + 1):                # a stage may wait for the projectile of a later one
        for s in stages:
            if s["at"] is None:
                _time(s, first, shots, flights, distance)
            if s["at"] is not None:
                for d in s["do"]:
                    if d["what"] == "projectile":
                        flights.setdefault(d["name"], (s["at"], d))
    last = max([s["at"] + max([d.get("length", 0.0) for d in s["do"] if not d.get("loops")] + [0.0]) for s in stages if s["at"] is not None] + [c.length for c in first], default=0.0)
    goes_on = any(d.get("loop") or d.get("loops") for s in stages for d in s["do"])
    for s in stages:
        if s["at"] is None and "the appearance ends" in s["when"]:
            s.update(**({"why": "when it is stopped: something in it goes on until then"} if goes_on else {"at": round(last, 3), "why": "after everything else"}))
        for w in s["when"]:
            if not (w in ("start", "the appearance ends") or w.startswith("never") or _NOTE.match(w) or _FLIGHT.match(w)):
                problems.append(f"{look['fqn']}, stage {s['stage']}: nobody knows here when '{w}' is")
    return stages, round(last, 3)


def _time(s: dict, first: List[Clip], shots: Dict[str, int], flights: dict, distance: float):
    """Sets when a stage begins, or why that is not known."""
    whys = []
    for w in s["when"]:
        if w == "start":
            return s.update(at=0.0, why="the start", sure=True)
        n, other, flight = note(w, s["guaranteed"], first), _NOTE.match(w), _FLIGHT.match(w)
        if n:
            if n.at is not None:
                return s.update(at=n.at, why=n.why, sure=n.sure)
            whys.append(n.why)
        elif other:
            whys.append(f"waits for note {other[1]} of the target's animation")
        elif flight and flight[1] not in shots:
            whys.append("no projectile of this name flies")
        elif flight and flight[2] == "times out":
            whys.append("only when the projectile finds nobody")
        elif flight and flight[1] not in flights:
            whys.append(f"when the projectile of stage {shots[flight[1]]} {'is near' if flight[2] == 'is near' else 'arrives'}; when that one starts is not known")
        elif flight:
            at, d = flights[flight[1]]
            way = max(0.0, distance - d["near"]) if flight[2] == "is near" else distance
            fly = d["time"] or (way / d["speed"] if d["speed"] else None)
            if fly is None:
                whys.append("the projectile has no speed")
                continue
            return s.update(at=round(at + fly, 3), sure=False, why=f"the projectile {'is near' if flight[2] == 'is near' else 'arrives'}: " +
                            (f"it always takes {d['time']:g} s" if d["time"] else f"{way:g} units at {d['speed']:g} a second"))
        elif w.startswith("never"):
            whys.append("never: nothing starts it")
    s["why"] = "; ".join(whys)


# ---- the whole ----
def costs(record: dict) -> List[dict]:
    out = []
    for e in record.get("effects", []):
        for s in e["sub"]:
            for name, p in s["Actions"]:
                if name.startswith("Spend") and (p.get("Amount") or p.get("AmountPercentOfMax") or p.get("AmountPercentOfCurrent")):
                    out.append({"what": name.removeprefix("Spend"), "amount": p.get("Amount") or 0, "percent": p.get("AmountPercentOfMax") or p.get("AmountPercentOfCurrent") or 0,
                                "effect": e["fqn"].split("/", 1)[-1], "sub": s["n"], "when": " and ".join(f"{c[0]} ({short(c[1])})" if c[1] else c[0] for c in s["Conditions"])})
    return out


def projectile_speed(record: dict) -> Tuple[float, str]:
    for look in record.get("appearances", []):
        for s in look.get("stages", []):
            for a in s["do"]:
                if "Projectile" in a["action"] and number(a["params"].get("Speed")):
                    return number(a["params"]["Speed"]), str(look.get("id", ""))
    for e in record.get("effects", []):
        for s in e["sub"]:
            for name, p in s["Actions"]:
                if name == "InvokeProjectile" and number(p.get("TravelSpeed")):
                    return number(p["TravelSpeed"]), ""
    return 0.0, ""


def timeline(kept: dict, cat, distance: float = 1.0) -> dict:
    r = kept["record"]
    if "fields" not in r:
        raise Refused("this number belongs to something else than an ability", 404, "no-ability")
    fields = r["fields"]
    problems: List[str] = []
    speed, _ = projectile_speed(r)
    begins = Begins(r, distance / speed if speed else None)
    out = {"id": str(r["id"]), "fqn": r["fqn"], "name": r.get("name", ""), "description": r.get("description", ""), "build": r.get("build", ""), "read": kept["read"], "distance": distance,
           "facts": [[what, strings(fields[f]), unit, f] for f, what, unit in FACTS if f in fields], "costs": costs(r), "appearances": []}
    known = {f for f, _, _ in FACTS}
    out["more"] = [[k, strings(v)] for k, v in fields.items() if k not in known]
    with closing(cat.open()) as db:
        for look in r.get("appearances", []):
            got = {"fqn": look["fqn"], "id": str(look.get("id", "")), "found": bool(look.get("found")), "begins": begins.of(look["fqn"]), "steps": [], "length": 0.0}
            if got["found"]:
                got["steps"], got["length"] = steps(look, distance, cat, db, problems)
            else:
                problems.append(f"{look['fqn']}: not in the client's data")
            out["appearances"].append(got)
        out["who"] = cat.ability(db, out["id"])
    line = out["who"] or {}
    out["same_name"] = [{"id": i, "fqn": fqn, "differs": differences(line, json.loads(other))} for i, fqn, other in line.pop("same_name", [])]
    out["does"] = [{"effect": e["fqn"].split("/", 1)[-1], "id": str(e["id"]), "lasts": number(e.get("duration_s")), "tick": number(e.get("tick_s")), "hidden": bool(e.get("IsHidden")),
                    "sub": [{"n": s["n"], **{k: [[a, short(p)] for a, p, *_ in s[q]] for k, q in (("on", "Triggers"), ("to", "TargetOverrides"), ("if", "Conditions"), ("set", "Initializers"), ("do", "Actions"))}}
                            for s in e["sub"] if any(s[q] for q in ("Triggers", "TargetOverrides", "Conditions", "Initializers", "Actions"))]} for e in r.get("effects", [])]
    out["problems"] = problems
    return out


def differences(a: dict, b: dict) -> List[str]:
    """In which of the listed facts another ability of the same name is different."""
    out = []
    for k in ("cast", "channel", "cooldown", "range", "min", "target", "cost", "passive"):
        if a.get(k) != b.get(k):
            out.append(f"{k} {b.get(k, 'none')}")
    if set(a.get("epp", ())) != set(b.get("epp", ())):
        out.append("other appearances")
    return out
