"""Makes the whole SWTOR package of NicJK from the user's own installation of Star Wars: The Old Republic.

usage: python -m swtorfx.build <SWTOR folder> <out.pk3> [--ja <base folder>] [--nicjk <japro-assets.pk3>]
       python -m swtorfx.build <SWTOR folder> --sets <package with skeletons> --out <new.pk3>

The first makes every effect, sound and icon of the Force powers and puts SWTOR's cast animations behind the frames of the skeletons that
japro-assets.pk3 has (without it: of Jedi Academy's own). The package belongs into the folder nicjk, where it is loaded after japro-assets.pk3.
The second copies a package and adds the same animations to every models/players/_humanoid_*/_humanoid.gla in it.

Needs Python 3.9 or later with numpy and Pillow, before Python 3.14 zstandard as well. Nothing is written but the package. It holds data of the game: do not publish it.
"""

from __future__ import annotations

import os
import re
import sys
import time
import zipfile
from typing import Dict, List, Optional, Tuple

from . import casts, pack, sound, tor

HERE = os.path.dirname(os.path.abspath(__file__))
NAME = "swtorfx_all"
OWN = "models/players/_humanoid_nicjk/_humanoid.gla"
GLA = re.compile(r"models/players/(_humanoid(?:_\w+)?)/_humanoid\.gla", re.I)
# The projectile of the cutscenes is a loose file that the game's archives do not have: this one of the game with four other values.
PROJECTILE = "art/fx/fxspec/darkforceblastprojectile.fxspec"
LIKE = "/art/fx/fxspec/abilities/sith_inquisitor/si_ball_lightning_projectile_01.fxspec"
OTHER = (("si_ball_lightning_projectile_core.prt", "cine_vfx_dark_force_projectile_missile.prt"),
         ("si_ball_lightning_proj_trail.prt", "cine_vfx_dark_force_projectile_missile_trail.prt"))

begun = time.time()


def say(text: str):
    print(f"[{time.time() - begun:4.0f} s] {text}", flush=True)


def assets(folder: str) -> str:
    for p in (folder, os.path.join(folder, "Assets"), os.path.dirname(os.path.abspath(folder))):
        if os.path.isdir(p) and any(n.lower().startswith("swtor_") and n.lower().endswith(".tor") for n in os.listdir(p)):
            return p
    raise SystemExit(f"{folder}: this folder has no installation of SWTOR (no Assets with swtor_*.tor)")


def projectile(like: bytes) -> bytes:
    s = like.decode("utf-16-le")
    bone = "<f name='_fxAttachBone'>"
    for old, new in OTHER:
        if s.count(old) != 1:
            raise ValueError("the game's own projectile is not as it was")
        at = s.index(old)
        s = s[:at] + new + s[at + len(old):]
        b = s.rindex(bone, 0, at) + len(bone)
        s = s[:b] + "vfx_hand_right" + s[b:]
    return s.encode("utf-16-le")


def effects(arch: tor.Archives) -> Dict[str, bytes]:
    known: Dict[str, Optional[bytes]] = {}

    def read(p: str) -> Optional[bytes]:
        if p not in known:
            known[p] = arch.read(p)
        return known[p]
    say("reading the list of sounds")
    p = pack.Pack(read, NAME, False, sound.of_game(arch))
    asked = [w for n in ("power_effects.txt", "power_icons.txt", "power_sounds.txt") for w in pack.words(os.path.join(HERE, n))]
    say(f"{len(asked)} effects, icons and sounds")
    pack.fill(p, asked, lambda i: say(f"  {i} of {len(asked)}") if i and i % 100 == 0 else None)
    like = read(LIKE)
    try:
        if like:
            for name in ("dark_blast_cinematic_projectile", "DarkForceBlastProjectile"):
                p.add(PROJECTILE, name, projectile(like))
    except (ValueError, UnicodeDecodeError) as e:
        say(f"  without the projectile of the cutscenes: {e}")
    for n in p.notes:
        print("  " + n)
    return p.finish(arch.build())


def skeletons(ja: str, nicjk: str) -> List[Tuple[str, bytes]]:
    found: Dict[str, Tuple[str, bytes]] = {}
    places = [nicjk] + [os.path.join(ja, f"assets{i}.pk3") for i in (3, 2, 1, 0) if ja]
    for f in places:
        if f and os.path.isfile(f):
            with zipfile.ZipFile(f) as z:
                for n in z.namelist():
                    m = GLA.fullmatch(n)
                    if m and m[1].lower() in ("_humanoid", "_humanoid_nicjk") and m[1].lower() not in found:
                        found[m[1].lower()] = (n, z.read(n))
    return list(found.values())


def with_casts(made: casts.Casts, name: str, gla: bytes) -> Dict[str, bytes]:
    new, cfg = made.onto(gla, name.lower() == OWN)
    return {name: new, name.rpartition("/")[0] + "/swtor_casts.cfg": cfg}


def option(argv: List[str], name: str) -> str:
    if name not in argv:
        return ""
    i = argv.index(name)
    if i + 1 >= len(argv):
        raise SystemExit(f"{name}: what is it?")
    del argv[i]
    return argv.pop(i)


def onto_sets(arch: tor.Archives, source: str, out: str):
    if os.path.abspath(source) == os.path.abspath(out):
        raise SystemExit("--out must be another file than --sets")
    with zipfile.ZipFile(source) as z:
        sets = [n for n in z.namelist() if GLA.fullmatch(n)]
        if not sets:
            raise SystemExit(f"{source}: no skeleton in it")
        done = {n.rpartition("/")[0].lower() + "/swtor_casts.cfg" for n in sets}
        if done & {n.lower() for n in z.namelist()}:
            raise SystemExit(f"{source} has the animations already")
        say("SWTOR's cast animations")
        made = casts.Casts(arch.read, say)
        with zipfile.ZipFile(out + ".part", "w", zipfile.ZIP_DEFLATED) as w:
            for i in z.infolist():
                if i.filename in sets:
                    gla = z.read(i)
                    say(f"  onto {i.filename.split('/')[2]}")
                    for n, d in with_casts(made, i.filename, gla).items():
                        w.writestr(zipfile.ZipInfo(n, (2020, 1, 1, 0, 0, 0)), d, zipfile.ZIP_DEFLATED)
                else:
                    w.writestr(i, z.read(i), i.compress_type)
    os.replace(out + ".part", out)


def main(argv: List[str]) -> int:
    argv = list(argv)
    sets, out, ja, nicjk, _ = (option(argv, n) for n in ("--sets", "--out", "--ja", "--nicjk", "--work"))
    if len(argv) == 2 and not sets and not out:
        out = argv.pop()
    if len(argv) != 1 or not out:
        print(__doc__)
        return 2
    if not out.lower().endswith(".pk3"):
        raise SystemExit(f"{out}: the name of a package ends in .pk3")
    try:
        arch = tor.Archives(assets(argv[0]))
        say(f"SWTOR {arch.build()}")
        if sets:
            onto_sets(arch, sets, out)
        else:
            files = effects(arch)
            bodies = skeletons(ja, nicjk)
            if bodies:
                say("SWTOR's cast animations")
                made = casts.Casts(arch.read, say)
                for n, gla in bodies:
                    say(f"  onto {n.split('/')[2]}")
                    files.update(with_casts(made, n, gla))
            else:
                say("no skeleton was given (--ja, --nicjk): without the cast animations")
            say("writing the package")
            pack.write(out, files)
    except (OSError, ValueError, zipfile.BadZipFile) as e:
        print(f"not made: {e}", file=sys.stderr)
        return 1
    finally:
        if os.path.exists(out + ".part"):
            os.remove(out + ".part")
    say(f"{out}: {os.path.getsize(out) / 1e6:.0f} MB")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
