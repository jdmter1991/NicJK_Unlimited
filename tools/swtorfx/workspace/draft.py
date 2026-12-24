"""Drafts of .ability files from a record, and a check of the format.

The game's own parser, codemp/game/bg_expforce.c, is the truth: its table of keys, its words and the rules of CheckAbility are read from the
source each time, so a new key is known here at once. A rule of the game that this page cannot check is named, not left out. The last word has
"expforce validate" in the game. Nothing is ever written outside the user's library.
"""

from __future__ import annotations

import glob
import os
import re
from typing import Callable, Dict, List, NamedTuple, Optional, Tuple

from . import RESERVED, Refused, ability, catalog, library

UNIT = 310                              # game units in a SWTOR unit (docs/swtorfx.md)
ID = re.compile(r"[a-z0-9_]+\Z")
MARK = re.compile(r"src:[0-9]{1,20}\Z")
_ENTRY = re.compile(r'\{\s*"(\w+)"\s*,\s*FT_(\w+)\s*,\s*OFS\(\s*\w+(?:\[\s*\d+\s*\])?\s*\)\s*,\s*(?:STR\(\s*(\w+)\s*\)|([-\w.]+)\s*,\s*([-\w.]+)\s*,\s*(\w+))\s*,\s*([\w |]+?)\s*\}')
_NAMES = re.compile(r"const char \*const\s+(\w+)\[\w*\]\s*=\s*\{(.*?)\}\s*;", re.S)
_TOKEN = re.compile(r'(?P<space>[ \t\r]+|//[^\n]*|/\*.*?\*/)|(?P<line>\n)|(?P<brace>[{}])|"(?P<quoted>[^"\n]*)"|(?P<word>(?:(?!//|/\*)[^\s{}"])+)|(?P<bad>.)', re.S)


class Field(NamedTuple):
    key: str
    type: str                           # INT, FLOAT, STRING, NAME, BITS
    least: float
    most: float                         # of a STRING: its size
    names: Tuple[str, ...]
    rule: bool                          # says where its number comes from
    fixed: bool


def _body(text: str, head: str) -> str:
    """What stands between the braces after head."""
    at = text.find(head)
    a = text.find("{", at) if at >= 0 else -1
    depth = 0
    for k in range(a, len(text)) if a >= 0 else ():
        depth += {"{": 1, "}": -1}.get(text[k], 0)
        if depth == 0:
            return text[a + 1:k]
    return ""


class Rules:
    """The format, as the game's source has it."""

    def __init__(self, source: str, header: str):
        defines = {"MAX_QPATH": 64, **{a: int(b) for a, b in re.findall(r"#define\s+(\w+)\s+(\d+)\b", header)}}
        file = re.search(r"#define\s+MAX_EXPFORCE_FILE\s+\(\s*(\d+)\s*\*\s*(\d+)\s*\)", header)
        self.file_size = int(file[1]) * int(file[2]) if file else 128 * 1024
        self.id_size = defines.get("EXPFORCE_ID", 48)
        self.fx_size = defines.get("EXPFORCE_FX", 128)
        size = lambda s: int(s) if s.isdigit() else defines.get(s, 48)
        sizes = {n: size(s) for n, s in re.findall(r"\b(\w+)\[(\w+)\]", _body(header, "typedef struct expForceDef_s"))}
        self.source_size = sizes.get("source", 96)
        names = {n: tuple(re.findall(r'"([^"]*)"', b)) for n, b in _NAMES.findall(source)}
        self.fields: Dict[str, Field] = {}
        for key, type_, string, least, most, words, flags in _ENTRY.findall(source):
            self.fields[key] = Field(key, type_, float(least or 0), float(sizes.get(string, 48)) if string else float(most), names.get(words, ()), "FF_RULE" in flags, "FF_FIXED" in flags)
        if not self.fields:
            raise Refused("the table of keys is not found in the game's source (bg_expforce.c): it is written in another way now", 503, "no-rules")
        table = _body(source, "static const field_t fields[]")
        self.unread = len(re.findall(r'\{\s*"', table)) - len(self.fields)
        self.slots, self.beams, self.moves = names.get("bgExpForceSlotNames", ()), names.get("beamNames", ()), names.get("moveNames", ("self", "host"))
        self.hands = names.get("bgExpForceHandNames", ())
        self.cosmetics = names.get("cosmeticNames", ())
        marks = set(re.findall(r'"(\w+)"', _body(source, "static qboolean IsMark")))
        self.marks = tuple(m for m in ("src", "calc", "nicjk") if m in marks) + tuple(sorted(marks - {"src", "calc", "nicjk"}))
        self.checks = re.findall(r'ParseMsg\( ps, qtrue, "([^"]*)"', _body(source, "static void CheckAbility"))
        look = _body(source, "static void ParseVisual")
        self.look = set(re.findall(r'Q_stricmp\(\s*key,\s*"(\w+)"', look))         # the words in a visual that are no place
        self.profile = set(re.findall(r'Q_stricmp\(\s*key,\s*"(\w+)"', _body(source, "static void ParseProfile")))
        places, span = re.search(r'"(?:again|%s) is followed by ([^"%]*?),? not by', source), re.search(r'"(?:again %s|%s %s) needs a number from (\d+) to (\d+)', source)
        self.again = tuple(re.split(r", | or ", places[1])) if places else self.slots
        self.times = (int(span[1]), int(span[2])) if span else (0, 1 << 31)            # of "again" and "stop"
        param = {n: size(s) for n, s in re.findall(r"\b(\w+)\[(\w+)\]", _body(header, "typedef struct expForceParam_s"))}
        self.param = param.get("name", 32), param.get("value", 64)
        # what hurts and what helps, by the keys: the game's source has the names of its own variables
        keys = {v: k for k, v in re.findall(r'\{\s*"(\w+)",\s*\w+,\s*OFS\(\s*(\w+)', table)}
        said = lambda word: tuple(keys[v] for v in re.findall(r"d->(\w+)", (re.search(word + r"\s*=([^;?]*)", _body(source, "static void CheckAbility")) or " _")[1]) if v in keys)
        self.hurts, self.helps = said("hostile") or HURTS, said("kindly") or HELPS
        ticks = re.search(r"#define\s+MAX_EXPFORCE_TICKS\s+(\d+)", header)
        self.ticks = int(ticks[1]) if ticks else 64

    @classmethod
    def of(cls, config) -> "Rules":
        file = config.need("rules")
        try:
            with open(file, encoding="utf-8", errors="replace") as f, open(os.path.splitext(file)[0] + ".h", encoding="utf-8", errors="replace") as h:
                return cls(f.read(), h.read())
        except OSError as e:
            raise Refused(f"the game's source cannot be read: {e.strerror}", 503, "no-rules") from None

    def as_dict(self) -> dict:
        return {"fields": [f._asdict() for f in self.fields.values()], "slots": self.slots, "moves": self.moves, "beams": self.beams, "marks": self.marks, "unread": self.unread,
                "unchecked": self.unchecked()}

    def unchecked(self) -> List[str]:
        """The rules of the game that this file does not know."""
        return [c for c in self.checks if c not in CHECKS] + [f"'{w}' in a visual" for w in sorted(self.look - {"beam", "moves", "hand", "again", "stop", "param", "fallback"})]

    def wrong(self, f: Field, value: str) -> str:
        """What is wrong with a value, "" when the game takes it."""
        if not value:
            return f"{f.key} has no value"
        if f.type == "STRING":
            return f"{f.key} has {len(value.encode())} characters, {int(f.most) - 1} is the most" if len(value.encode()) >= f.most else ""
        if f.type == "NAME":
            return "" if value.lower() in f.names else f"{f.key} cannot be '{value}'"
        if f.type == "BITS":
            bad = next((w for w in value.lower().split() if w not in f.names and w not in ("all", "any", "none")), None)
            return f"{f.key} cannot be '{bad}'" if bad else ""
        if f.type not in ("INT", "FLOAT"):
            return ""
        if not re.fullmatch(r"[-+]?(?=\d|\.\d)\d*\.?\d*", value, re.A) or sum(c.isdigit() for c in value) > 15 or (f.type == "INT" and float(value) != int(float(value))):
            return f"{f.key} needs {'a whole' if f.type == 'INT' else 'a'} number, not '{value}'"
        return "" if f.least <= float(value) <= f.most else f"{f.key} is {value}, it must be from {f.least:g} to {f.most:g}"


# ---- reading .ability files ----
class Block:
    def __init__(self, type_: str, name: str, line: int):
        self.type, self.name, self.line = type_, name, line
        self.values: Dict[str, str] = {}
        self.marks: Dict[str, str] = {}
        self.modes: Dict[int, Dict[str, str]] = {}
        self.rows: List[List[str]] = []         # each line as its words


def _tokens(text: str) -> Tuple[List[Tuple[str, str, int]], List[Tuple[int, str]]]:
    out, bad, line = [], [], 1
    for m in _TOKEN.finditer(text):
        kind = m.lastgroup
        if kind == "space":
            line += m[0].count("\n")
        elif kind == "line":
            out.append(("line", "", line))
            line += 1
        elif kind == "bad":
            bad.append((line, "a quote does not end on its line" if m[0] == '"' else f"'{m[0]}' is not expected here"))
        else:
            out.append((kind, m[kind], line))
    return out, bad


def read(text: str, rules: Rules) -> Tuple[List[Block], List[Tuple[int, str]]]:
    """The blocks of a file, and (line, what is wrong), in the words of the game's own reader."""
    tokens, errors = _tokens(text.removeprefix("\ufeff"))
    if len(text.encode("utf-8")) > rules.file_size:
        errors.append((1, f"the file is larger than {rules.file_size} bytes"))
    blocks: List[Block] = []
    say = lambda line, what: errors.append((line, what))
    at = 0

    def words() -> Tuple[List[Tuple[str, str, int]], Optional[str]]:
        """The rest of a line and the brace that ends it."""
        nonlocal at
        out = []
        while at < len(tokens):
            t = tokens[at]
            if t[0] == "brace":
                return out, t[1]
            at += 1
            if t[0] == "line":
                if out:
                    return out, None
                continue
            out.append(t)
        return out, "end"

    def field(row, into: Dict[str, str], marks: Dict[str, str], mode: bool):
        key, line = row[0][1].lower(), row[0][2]
        f = rules.fields.get(key)
        if f is None:
            return say(line, f"unknown key '{row[0][1]}'")
        if mode and f.fixed:
            return say(line, f"{key} cannot be changed")
        wrong = rules.wrong(f, row[1][1] if len(row) > 1 else "")
        if wrong:
            return say(line, wrong)
        into[key] = row[1][1]
        rest = [r[1] for r in row[2:]]
        if f.rule:
            if not rest or not (rest[0].lower() in rules.marks or rest[0].lower().startswith("src:")):
                return say(line, f"{key} does not say where it comes from (src, src:<record>, calc or nicjk)")
            marks[key] = rest.pop(0)
        if rest:
            say(line, f"'{rest[0]}' is too much on this line")

    def inside(b: Block, mode: Optional[int] = None):
        nonlocal at
        while True:
            row, brace = words()
            if row:
                line, low = row[0][2], row[0][1].lower()
                b.rows.append([r[1] for r in row])
                if mode is not None:
                    field(row, b.modes.setdefault(mode, {}), {}, True)
                elif b.type == "ability" and low == "source":
                    if len(row) < 2 or len(row[1][1]) >= rules.source_size or (len(row) > 2 and not re.fullmatch(r"[0-9]{1,23}", row[2][1])) or len(row) > 3:
                        say(line, "source needs a record name, and its number")
                    b.values["source"] = " ".join(r[1] for r in row[1:])
                elif b.type == "ability" and low == "mode":
                    while brace is None and at < len(tokens) and tokens[at][0] == "line":
                        at += 1
                    if len(row) != 2 or row[1][1] not in ("1", "2") or at >= len(tokens) or tokens[at][1] != "{":
                        say(line, "mode is followed by 1 or 2 and its values in { }")
                        continue
                    at += 1
                    inside(b, int(row[1][1]))
                    continue
                elif b.type == "ability":
                    field(row, b.values, b.marks, False)
                elif b.type == "visual":
                    visual(b, row)
                elif b.type == "profile" and low not in rules.profile or b.type == "cosmetic" and low not in rules.cosmetics:
                    say(line, f"unknown key '{row[0][1]}'")
                elif b.type == "profile" and low == "set" and len(row) > 3:
                    f = rules.fields.get(row[2][1].lower())
                    wrong = "cannot be changed" if f and f.fixed else f"unknown key '{row[2][1]}'" if f is None else rules.wrong(f, row[3][1])
                    if wrong:
                        say(line, wrong)
            if brace == "{":
                at += 1
                say(tokens[at - 1][2], "'{' is not expected here")
                inside(Block("", "", 0))
            elif brace == "}":
                at += 1
                return
            elif brace == "end":
                return say(b.line, f"the file ends inside the {b.type or 'block'} {b.name}")

    def visual(b: Block, row):
        line, low = row[0][2], row[0][1].lower()
        words = {"beam": rules.beams, "moves": rules.moves, "hand": rules.hands}.get(low)
        if words:
            if len(row) != 2 or row[1][1].lower() not in words:
                say(line, f"{low} cannot be '{row[1][1] if len(row) > 1 else ''}'")
            else:
                b.values[low] = row[1][1]
            return
        if low in ("again", "stop") and low in rules.look:
            places, (least, most) = rules.again if low == "again" else rules.slots, rules.times
            if len(row) != 3 or row[1][1].lower() not in places or not re.fullmatch(r"\d{1,9}", row[2][1], re.A) or not least <= int(row[2][1]) <= most:
                return say(line, f"{low} needs {', '.join(places)} and a number from {least} to {most}")
            b.values[f"{low} {row[1][1].lower()}"] = row[2][1]
            return
        if low == "param" and low in rules.look:
            if len(row) != 4 or row[1][1].lower() not in rules.slots or not all(0 < len(w[1].encode()) < most for w, most in zip(row[2:], rules.param)):
                return say(line, f"param needs a place, a name of up to {rules.param[0] - 1} characters and a value of up to {rules.param[1] - 1}")
            return
        if low in rules.look - {"fallback"}:
            return                                                                   # newer than this file: unchecked() says so
        back = low == "fallback"
        slot, rest = (row[1][1].lower() if len(row) > 1 else "", row[2:]) if back else (low, row[1:])
        if slot not in rules.slots:
            return say(line, f"unknown key '{row[0][1]}'" if not back else f"fallback is followed by a place, '{slot}' is none")
        if not rest or not rest[0][1] or len(rest[0][1].encode()) >= (64 if back else rules.fx_size):
            return say(line, "the name of the effect is missing or too long")
        if len(rest) > (1 if back else 2) or (len(rest) == 2 and not (re.fullmatch(r"\d{1,5}", rest[1][1], re.A) and int(rest[1][1]) <= 60000)):
            return say(line, "after the effect only a delay from 0 to 60000 may stand")
        b.values[("fallback " if back else "") + slot] = rest[0][1]

    while at < len(tokens):
        if tokens[at][0] == "line":
            at += 1
            continue
        row, brace = words()
        if not row:
            at += 1
            say(tokens[at - 1][2], "ability, visual, profile or cosmetic expected")
            if brace == "{":
                inside(Block("", "", 0))
            continue
        line = row[0][2]
        type_, name = row[0][1].lower(), row[1][1] if len(row) > 1 else ""
        while at < len(tokens) and tokens[at][0] == "line":
            at += 1
        known = type_ in ("ability", "visual", "profile", "cosmetic")
        if not known:
            say(line, f"ability, visual, profile or cosmetic expected, not '{row[0][1]}'")
        elif len(row) != 2 or not good_id(name, rules):
            say(line, f"'{name}' is no id for this {type_}")
        if at >= len(tokens) or tokens[at][1] != "{" or tokens[at][0] != "brace":
            say(line, f"'{{' expected after {type_} {name}")
            continue
        at += 1
        b = Block(type_ if known else "", name, line)
        inside(b)
        if known:
            if any(x.type == type_ and x.name == name for x in blocks) and type_ != "cosmetic":
                say(line, f"a second {type_} {name}")
            blocks.append(b)
    return blocks, sorted(errors)


def good_id(name: str, rules: Rules) -> bool:
    return bool(ID.match(name)) and len(name) < rules.id_size


class _Values:
    """The values of a power for the rules of CheckAbility, with what the game takes when a key is not there."""

    def __init__(self, b: Block, rules: Rules):
        self.rules, self.v = rules, b.values

    def n(self, key: str, default: float = 0) -> float:
        return float(self.v.get(key, default))

    def w(self, key: str, default: str = "") -> str:
        return self.v.get(key, default).lower()

    @property
    def users(self) -> bool:
        return any(x not in ("any", "none") for x in self.w("users").split())

    @property
    def ticks(self) -> int:
        tick = int(self.n("tick_ms"))
        return 0 if tick <= 0 or self.n("channel_ms") < self.n("first_tick_ms") else 1 + int(self.n("channel_ms") - self.n("first_tick_ms")) // tick


def _real(d: _Values) -> bool:
    return bool(d.w("kind")) and d.w("kind") != "cinematic"


_no_channel = lambda d: d.n("channel_ms") <= 0 or d.n("tick_ms") <= 0 or d.n("first_tick_ms") > d.n("channel_ms")
# The rules of CheckAbility by the text that the game prints: true when the power breaks it. Only those that the game's source still has are asked.
HURTS, HELPS = ("damage", "damage_tick", "damage_over", "stun_ms", "root_ms", "slow_ms"), ("heal", "heal_tick", "heal_over", "shield")


def _over(d: "_Values") -> bool:
    """Whether what goes on after the hit (over_ms and the rest) does not fit together."""
    whole, tick, does = d.n("over_ms"), d.n("over_tick_ms"), bool(d.n("damage_over") or d.n("heal_over"))
    return tick < 100 or tick > whole or not does or whole // tick > d.rules.ticks if whole else bool(tick or does)


CHECKS: Dict[str, Callable[[_Values], bool]] = {
    "%s has no name": lambda d: not d.w("name"),
    "%s has no kind": lambda d: not d.w("kind"),
    "%s is cinematic: it cannot have a cost, a cooldown, damage or healing":
        lambda d: d.w("kind") == "cinematic" and any(d.n(k) for k in ("cost", "cost_tick", "cooldown_ms", *d.rules.hurts, *d.rules.helps)),
    "%s has no speed": lambda d: d.w("kind") in ("cinematic", "projectile") and d.n("speed") <= 0 and not d.n("flight_ms"),
    "%s has no users": lambda d: _real(d) and not d.users,
    "%s has no power: whose rules does it follow (duels, absorb, forbidden powers)": lambda d: _real(d) and not d.w("power"),
    "%s has no range": lambda d: _real(d) and d.w("target", "enemy") != "self" and d.n("range") <= 0,
    "%s is a channel: it needs channel_ms and tick_ms, and its first tick inside them": lambda d: d.w("kind") == "channel" and _no_channel(d),
    "%s has %d ticks, %d is the most": lambda d: d.w("kind") == "channel" and not _no_channel(d) and d.ticks > d.rules.ticks,
    "%s is a channel: it needs damage_tick and heal_tick": lambda d: d.w("kind") == "channel" and bool(d.n("damage") or d.n("heal")),
    "%s is a channel: its target cannot be aim": lambda d: d.w("kind") == "channel" and d.w("target") == "aim",
    "%s is no channel, it cannot have channel_ms, damage_tick, heal_tick or cost_tick":
        lambda d: _real(d) and d.w("kind") != "channel" and any(d.n(k) for k in ("channel_ms", "damage_tick", "heal_tick", "cost_tick")),
    "%s has no cast_ms": lambda d: d.w("kind") == "cast" and not d.n("cast_ms"),
    "%s would hurt a friend or heal an enemy":
        lambda d: _real(d) and any(d.n(k) for k in (d.rules.helps if d.w("target", "enemy") in ("enemy", "aim") else d.rules.hurts)),
    "%s: over_ms, over_tick_ms (100 or more) and damage_over or heal_over belong together, with %d ticks at most": lambda d: _real(d) and _over(d),
    "%s: slow and slow_ms belong together": lambda d: _real(d) and bool(d.n("slow")) != bool(d.n("slow_ms")),
    "%s: shield and shield_ms belong together, shield_lock_ms needs them":
        lambda d: _real(d) and (bool(d.n("shield")) != bool(d.n("shield_ms")) or bool(d.n("shield_lock_ms")) and not d.n("shield")),
    "%s: range_min must be below range, and it is only for enemy and aim":
        lambda d: _real(d) and d.n("range_min") > 0 and (d.n("range_min") >= d.n("range") or d.w("target", "enemy") not in ("enemy", "aim")),
    "%s: charges need cooldown_ms, together an hour at most, and no group":
        lambda d: _real(d) and d.n("charges") > 1 and (not d.n("cooldown_ms") or bool(d.w("group")) or d.n("charges") * d.n("cooldown_ms") > 3600000),
    "%s: status_break_ms needs stun_ms or root_ms": lambda d: _real(d) and bool(d.n("status_break_ms")) and not d.n("stun_ms") and not d.n("root_ms"),
}


def check(b: Block, rules: Rules) -> List[str]:
    """What the game would say about a power whose lines are all right: its values together."""
    d = _Values(b, rules)
    said = [m.replace("%s", b.name, 1) for m in rules.checks if m in CHECKS and CHECKS[m](d)]
    return [(m.replace("%d", str(d.ticks), 1) if m.count("%d") > 1 else m).replace("%d", str(rules.ticks), 1) for m in said]


def taken(config, rules: Rules) -> Dict[str, str]:
    """The ids of powers and visuals that the game's own files have, with the file."""
    out = {}
    for file in sorted(glob.glob(os.path.join(glob.escape(config.path("abilities_folder")), "*.ability"))) if config.path("abilities_folder") else ():
        with open(file, encoding="utf-8", errors="replace") as f:
            for b in read(f.read(), rules)[0]:
                out.setdefault(b.name, os.path.basename(file))
    return out


# ---- a draft from a record ----
class Line(NamedTuple):
    value: str
    mark: str
    why: str


def _ms(seconds: float) -> str:
    return str(int(round(seconds * 1000)))


def proposal(kept: dict, rules: Rules) -> Tuple[Dict[str, Line], Dict[str, str], Dict[str, str], List[dict]]:
    """(values, what is open and why, the visual, all effects to choose from) as far as the record says it."""
    r = kept["record"]
    f = r["fields"]
    n = lambda k: ability.number(f.get(k))
    out: Dict[str, Line] = {}
    open_: Dict[str, str] = {}
    speed, look_id = ability.projectile_speed(r)
    channel, cast = n("ablChannelingTime"), n("ablCastingTime")
    kind = "channel" if channel else "projectile" if speed else "cast" if cast else "instant"
    out["name"] = Line(re.sub(r'["\s]+', " ", r.get("name") or r["fqn"].split(".")[-1].replace("_", " ").title()).strip()[:int(rules.fields["name"].most) - 1] if "name" in rules.fields else "", "", "")
    out["kind"] = Line(kind, "", {"channel": "the record has a channel time", "projectile": "the record has a projectile", "cast": "the record has a cast time", "instant": "no cast, no channel, no projectile"}[kind])
    rule = str(f.get("ablTargetRule", ""))
    target = {"tgtRuleAttackable": "enemy", "tgtRuleFriendly": "ally"}.get(rule)
    if target:
        out["target"] = Line(target, "", f"the record's rule is {rule}")
    else:
        open_["target"] = f"the record's rule is {rule or 'none'}: enemy, aim, self or ally?"
    open_["power"] = "whose rules does it follow (duels, absorb, forbidden powers)? The record does not know the game's own powers"
    open_["users"] = "who may use it: player, bot, npc"
    effects = r.get("effects", [])
    choices: List[dict] = []
    first: List[Tuple[ability.Note, dict, dict]] = []
    for look in r.get("appearances", []):
        begin = ability.clips(look)
        for s in look.get("stages", []):
            note = next(filter(None, (ability.note(w, False, begin) for w in s["when"])), None)
            for a in s["do"]:
                p, path = a["params"], (a.get("fx") or {}).get("path") or ""
                shot = "Projectile" in a["action"]
                if path and not a.get("audio"):
                    choices.append({"path": path.removeprefix("/art/fx/fxspec/").removesuffix(".fxspec"), "caster": p.get("fxCaster", ""), "target": p.get("fxTarget", ""), "projectile": shot,
                                    "when": s["when"][0], "stage": s["stage"], "look": look["fqn"], "with_shot": any("Projectile" in x["action"] for x in s["do"])})
                if (path and not a.get("audio") or shot) and note and note.at:
                    first.append((note, look, s))
    if cast:
        out["cast_ms"] = Line(_ms(cast), "src", "")
    elif first and kind in ("projectile", "instant"):
        note, look, s = min(first, key=lambda x: x[0].at)
        out["cast_ms"] = Line(_ms(note.at), f"src:{look['id']}", _clean(f"stage {s['stage']} of its appearance, {note.why}", 240))
        if note.clip.length > note.at:
            out["recovery_ms"] = Line(_ms(note.clip.length - note.at), "calc", f"the rest of the clip {note.clip.name}, {note.clip.length:g} s long")
    if channel:
        out["channel_ms"] = Line(_ms(channel), "src", "")
        tick = min((ability.number(e.get("tick_s")) for e in effects if e.get("tick_s")), default=0)
        if tick:
            out["tick_ms"] = Line(_ms(tick), "src", "")
        else:
            open_["tick_ms"] = "the record's effects have no interval"
    if n("ablCooldownTime"):
        out["cooldown_ms"] = Line(_ms(n("ablCooldownTime")), "src", "")
    if n("ablMaxRange"):
        out["range"] = Line(f"{n('ablMaxRange') * UNIT:g}", "calc", f"{n('ablMaxRange'):g} units of the source")
    elif target or not rule:
        open_["range"] = "the record has none"
    if n("ablTargetArc"):
        out["arc"] = Line(f"{n('ablTargetArc'):g}", "src", "")
    if speed:
        out["speed"] = Line(f"{speed * UNIT:g}", "calc", f"{speed:g} units a second" + (f", record {look_id}" if look_id else ""))
    for e in effects:
        for s in e["sub"]:
            for name, p in s["TargetOverrides"]:
                if name.startswith("Aoe") and p.get("Radius") and "radius" not in out:
                    out["radius"] = Line(f"{ability.number(p['Radius']) * UNIT:g}", "calc", f"{ability.number(p['Radius']):g} units ({name})")
                    if p.get("MaxTargets"):
                        out["max_targets"] = Line(str(int(p["MaxTargets"])), "src", "")
    spent = ability.costs(r)
    cost = "cost_tick" if channel else "cost"
    if f.get("ablForceCost"):
        out["cost"] = Line(f"{n('ablForceCost'):g}", "src", "")
    else:
        open_[cost] = "the record names no cost" if not spent else "spent by an effect: " + "; ".join(sorted({f"{c['what']} {c['amount']:g}" + (f" ({c['percent']:g} %)" if c["percent"] else "") for c in spent}))
    hits = [(name, p) for e in effects for s in e["sub"] for name, p in s["Actions"] if name in ("SpellDamage", "WeaponDamage", "Heal")]
    friend = target == "ally" or bool(hits) and all(name == "Heal" for name, _ in hits)
    share = sorted({ability.number(p.get(k)) for _, p in hits for k in ("StandardHealthPercentMin", "StandardHealthPercentMax") if p.get(k)})
    factor = sorted({ability.number(p.get("Coefficient")) for _, p in hits if p.get("Coefficient")})
    if hits or target != "ally":
        open_[("heal" if friend else "damage") + ("_tick" if channel else "")] = "never taken from the source: the client has no formula" + (
            f"; it names {' to '.join('%g' % x for x in ([share[0], share[-1]] if len(share) > 1 else share))} of a standard health" if share else "") + (f" and a coefficient of {', '.join('%g' % x for x in factor)}" if factor else "")
    return out, open_, _look(choices), choices


def _look(choices: List[dict]) -> Dict[str, str]:
    """Which effect goes where, as far as the record's stages say it."""
    out: Dict[str, str] = {}
    put = lambda slot, c: out.setdefault(slot, c["path"])
    for c in choices:
        ends = "channel_end" in c["look"] or c["look"].endswith("_end")
        if c["projectile"]:
            put("projectile", c)
            out["moves"] = "host"
        elif "hits" in c["when"]:
            put("impact", c)
        elif c["with_shot"] and c["caster"] == "Caster" and c["target"] == "Target":
            put("projectile", c)
            out.setdefault("moves", "self")
        elif ends:
            put("end", c)
        elif c["caster"] == "Caster":
            put("caster", c)
        elif c["caster"] in ("Target", "GroundTarget"):
            put("target", c)
    return out


def _clean(text, most: int) -> str:
    return re.sub(r"[\x00-\x1f\x7f]+", " ", str(text)).replace("*/", "* /").strip()[:most]


def _row(key: str, value: str, mark: str = "", why: str = "") -> str:
    tabs = lambda s, width: "\t" * max(1, (width - len(s) + 3) // 4)
    line = f"\t{key}{tabs(key, 16)}{value}"
    if mark:
        line += tabs(value, 8) + mark
    return line + (("\t" if mark else "\t\t") + "// " + why if why else "")


def make(config, records, cat: catalog.Catalog, body: dict) -> dict:
    """The text of a draft with what is open and what is wrong. body: record, id, values {key: [value, origin, why]}, visual {slot: effect}."""
    rules = Rules.of(config)
    number, name = str(body.get("record", "")), str(body.get("id", ""))
    if not good_id(name, rules):
        raise Refused(f"an id has a to z, 0 to 9 and _, up to {rules.id_size - 1} characters", 400, "bad-id")
    if RESERVED.match(name):
        raise Refused(f"Windows keeps the name '{name}' for itself: take another id", 400, "bad-id")
    own, look = body.get("values") or {}, body.get("visual")
    if not isinstance(own, dict) or not (look is None or isinstance(look, dict)):
        raise Refused("values and visual are objects", 400, "bad-draft")
    kept = records.read(number)
    r = kept["record"]
    lines, open_, proposed, choices = proposal(kept, rules)
    notes: List[str] = [f"this game has no key {k}: left out" for k in [*lines, *open_] if k not in rules.fields]
    lines = {k: v for k, v in lines.items() if k in rules.fields}
    open_ = {k: v for k, v in open_.items() if k in rules.fields}
    errors: List[str] = []
    for key, v in own.items():
        f = rules.fields.get(key)
        v = v if isinstance(v, list) else [v]
        value, mark, why = (str(v[0]).strip() if v else ""), str(v[1]).strip() if len(v) > 1 and v[1] else "", _clean(v[2], 200) if len(v) > 2 and v[2] else ""
        if f is None:
            errors.append(f"unknown key '{_clean(key, 40)}'")
            continue
        if not value:
            lines.pop(key, None)                    # (taken out by the user)
            continue
        wrong = rules.wrong(f, value) or ("a value cannot hold a quote or a brace" if re.search(r'["{}\x00-\x1f]', value) else "")
        if f.rule and not wrong and not (mark in rules.marks or MARK.match(mark)):
            wrong = f"{key} does not say where it comes from (src, src:<record>, calc or nicjk)"
        if wrong:
            errors.append(wrong)
            continue
        lines[key] = Line(value, mark if f.rule else "", why)
        open_.pop(key, None)
    file = taken(config, rules).get(name)
    if file:
        errors.append(f"the id {name} is taken: {file}")
    visual = {k: str(v).strip() for k, v in (look if look is not None else proposed).items() if v}
    for slot, v in visual.items():
        if slot not in (*rules.slots, "moves") or (slot == "moves" and v not in rules.moves) or (slot != "moves" and not re.fullmatch(r"[\w/\-. ()+&']+", v, re.A)):
            errors.append(f"visual: {_clean(slot, 40)} cannot be '{_clean(v, 60)}'")
    visual = {k: v for k, v in visual.items() if k in (*rules.slots, "moves")}
    build = _clean(r.get("build", ""), 120)
    o = [f"// {_clean(r.get('name') or name, 60)}, from the record {r['fqn']} (build {build})."]
    if open_:
        o += ["// DRAFT, not complete. The game does not read this file. Still open:"] + [f"//   {k}: {v}" for k, v in open_.items()]
    o += ["", f"ability {name}", "{"]
    order = list(rules.fields.values())
    first = next((i for i, f in enumerate(order) if f.rule), len(order))
    group = lambda i, f: 2 if f.rule else 3 if i > first else 0 if f.type == "STRING" else 1
    lines["visual"] = Line(name, "", "")
    shown = []
    for wanted in range(4):
        rows = []
        for i, f in enumerate(order):
            if group(i, f) != wanted:
                continue
            if f.key in lines:
                v = lines[f.key]
                quoted = f.type in ("BITS",) or f.type == "STRING" and (f.key == "name" or re.search(r"[^A-Za-z0-9_]", v.value))
                rows.append(_row(f.key, f'"{v.value}"' if quoted else v.value, v.mark, v.why))
                shown.append({"key": f.key, "value": v.value, "mark": v.mark, "why": v.why, "own": f.key in own})
            elif f.key in open_:
                rows.append(f"//\t{f.key}\t\t?\t\t// {open_[f.key]}")
            if f.key == "name":
                rows.append(_row("source", f'"{r["fqn"]}" {r["id"]}'))
        o += rows + ([""] if rows else [])
    while o[-1] == "":
        o.pop()
    o += ["}", "", f"visual {name}", "{"]
    o += [_row(s, visual[s] if s == "moves" else f'"{visual[s]}"') for s in ("moves", *rules.slots) if visual.get(s)]
    o += ["}", ""]
    text = "\n".join(o)
    blocks, wrong = read(text, rules)
    errors += [f"line {line}: {what}" for line, what in wrong]
    if not open_ and not errors:
        errors += [e for b in blocks if b.type == "ability" for e in check(b, rules)]
    named = [(s, visual[s]) for s in rules.slots if visual.get(s)]
    try:
        there = cat.there(v for _, v in named)
        warnings = [f"visual, {s}: {_clean(v, 100)} is no effect of the game's files" for s, v in named if v not in there]
    except Refused as e:
        warnings = [f"visual: whether these effects are there was not looked at, {e}"]
    notes += [f"the game also checks this, the page does not: {c}" for c in rules.unchecked()]
    if rules.unread:
        notes.append(f"{rules.unread} keys of the game's table could not be read")
    return {"id": name, "text": text, "open": [{"key": k, "why": v} for k, v in open_.items()], "errors": list(dict.fromkeys(errors)), "warnings": warnings, "notes": notes, "values": shown, "visual": visual, "choices": choices,
            "complete": not open_ and not errors}


def save(config, records, cat: catalog.Catalog, body: dict) -> dict:
    """Into library/drafts: <id>.ability when it is complete, <id>.ability.txt while something is open. What stood there goes to removed/."""
    got = make(config, records, cat, body)
    if got["errors"]:
        raise Refused("not saved: " + "; ".join(got["errors"][:3]), 400, "bad-draft")
    folder = os.path.join(config.library, "drafts")
    name, other = (got["id"] + ending for ending in ((".ability", ".ability.txt") if got["complete"] else (".ability.txt", ".ability")))
    with library.LOCK:
        library.put_file(folder, name, got["text"], True)
        if os.path.exists(os.path.join(folder, other)):
            library.take_away(folder, other)
    return {**got, "file": f"library/drafts/{name}"}
