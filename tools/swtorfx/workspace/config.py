"""workspace.json: where this PC keeps the index and the rest. Paths in it start at its own folder. Only "index" is needed; each other
entry that is not there switches one thing off, and status() says which and why. Commands come from this file only, never from a request.
"""

from __future__ import annotations

import glob
import json
import os
import re
from typing import Dict, List, NamedTuple

from . import Refused

FILE = "workspace.json"
HERE = os.path.dirname(os.path.abspath(__file__))
REPOSITORY = os.path.dirname(os.path.dirname(os.path.dirname(HERE)))


class Entry(NamedTuple):
    many: bool
    what: str               # what works only with it


ENTRIES = {
    "index": Entry(False, "everything: the effects themselves (python -m swtorfx.corpus build --keep)"),
    "problems": Entry(False, "compile problems, conditions, and the textures of arcs, projectors and lights in searches"),
    "draws": Entry(True, "what drew nothing or went over a limit in the last run over all effects"),
    "abilities": Entry(False, "abilities, appearances, classes and NPCs"),
    "styles": Entry(False, "the shown names of the Force classes and disciplines"),
    "users": Entry(False, "scenes and other objects that name an effect"),
    "maps": Entry(True, "effects placed in extracted maps"),
    "loose": Entry(True, "effects that are not in the archives"),
    "assets": Entry(False, "exports, and whether a texture, a model or this build is still what the game has"),
    "durasteel": Entry(False, "sounds in exports"),
    "tool": Entry(False, "the test run of an export"),
    "ability_tool": Entry(False, "the timeline of an ability"),
    "rules": Entry(False, "ability drafts (codemp/game/bg_expforce.c)"),
    "abilities_folder": Entry(False, "ability drafts: the ids that are taken"),
}
DEFAULTS = {"rules": os.path.join(REPOSITORY, "codemp", "game", "bg_expforce.c"),
            "abilities_folder": os.path.join(REPOSITORY, "assets", "japro", "ext_data", "forceabilities")}


class Config:
    def __init__(self, work: str):
        self.work = os.path.abspath(work)
        file = os.path.join(self.work, FILE)
        try:
            with open(file, encoding="utf-8") as f:
                self.values = json.load(f)
        except OSError:
            raise Refused(f"there is no {FILE} in {self.work}", 503, "no-config") from None
        except ValueError as e:
            raise Refused(f"{file}: {e}", 503, "bad-config") from None
        if not isinstance(self.values, dict) or self.values.get("format") != 1:
            raise Refused(f'{file}: "format" is not 1', 503, "bad-config")
        self.unknown = sorted(set(self.values) - set(ENTRIES) - {"format"})
        self.cache = os.path.join(self.work, "cache", "workspace")
        self.library = os.path.join(self.work, "library")

    def _full(self, p: str) -> str:
        return os.path.normpath(os.path.join(self.work, os.path.expandvars(p)))

    def path(self, name: str) -> str:
        """The file or folder of an entry, "" when it is not named or not there."""
        p = self.values.get(name) or DEFAULTS.get(name)
        if not isinstance(p, str):
            return ""
        p = self._full(p)
        return p if os.path.exists(p) else ""

    def paths(self, name: str) -> List[str]:
        """The files and folders of a list, with * and ? in them."""
        v = self.values.get(name) or []
        return sorted({q for p in ([v] if isinstance(v, str) else v) for q in glob.glob(self._full(p))})

    def need(self, name: str) -> str:
        p = self.path(name)
        if not p:
            raise Refused(f'"{name}" is missing in {FILE}: {ENTRIES[name].what}', 503, "switched-off")
        return p

    def ability_command(self, record: str) -> Dict[str, object]:
        """What prints the record of an ability: {"args", "cwd"}. {id} takes digits only."""
        t = self.values.get("ability_tool")
        if not (isinstance(t, dict) and isinstance(t.get("command"), list) and t["command"] and all(isinstance(a, str) for a in t["command"])):
            raise Refused(f'"ability_tool" is missing in {FILE}: {ENTRIES["ability_tool"].what}', 503, "switched-off")
        if not re.fullmatch(r"[0-9]{1,20}", record):
            raise Refused("an ability is given by its number", 400, "bad-id")
        return {"args": [a.replace("{id}", record) for a in t["command"]], "cwd": self._full(t.get("cwd", "."))}

    def status(self) -> List[dict]:
        out = []
        for name, e in ENTRIES.items():
            v = self.values.get(name) or DEFAULTS.get(name)
            on = isinstance(v, dict) if name == "ability_tool" else bool(self.paths(name) if e.many else self.path(name))
            why = "" if on else f"not named in {FILE}" if not v else "not there: " + (v if isinstance(v, str) else ", ".join(v) if isinstance(v, list) else "?")
            out.append({"name": name, "on": on, "what": e.what, "why": why})
        return out
