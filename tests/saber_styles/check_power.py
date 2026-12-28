"""Compare JA saber power at each millisecond with a trusted local OpenJK tree."""
import argparse
import math
from pathlib import Path
import re

from check_motion import moves, read, required
from check_restore import GAME, ROOT, compile_test


def function(source, name):
    return required(r"(?m)^((?:static\s+QINLINE\s+)?int\s+" + name +
                    r"\s*\([^;{}]*\)\s*\{.*?^\})", source)


def animations():
    header = read(GAME / "anims.h")
    entries = required(r"(FACE_TALK0\b.*?)\bMAX_ANIMATIONS\b", header)
    shared = re.sub(r"#ifdef\s+_CGAME.*?#endif", "", entries, flags=re.S)
    symbols = [s.strip() for s in shared.split(",") if s.strip()]
    if any(not re.fullmatch(r"[A-Za-z_]\w*", s) for s in symbols):
        raise ValueError("Unrecognized animation enumeration")
    return symbols


def lengths(model):
    table = read(ROOT / "assets" / "japro" / "models" / "players" / model / "animation.cfg")
    fields = re.findall(r"(?m)^\s*(BOTH_\w+)\s+-?\d+\s+(\d+)\s+-?\d+\s+(-?[\d.]+)", table)
    return {name: int(n) * math.ceil(1000 / abs(float(fps)))
            for name, n, fps in fields if int(n) and float(fps)}


def samples(reference, symbols):
    first = symbols.index("BOTH_A1_T__B_")
    last = symbols.index("BOTH_D1_B____")
    stride = symbols.index("BOTH_A2_T__B_") - first
    tables = [lengths(model) for model in ("_humanoid", "_humanoid_nicjk")]
    data = moves(reference)
    if len(data) != 162 or stride != 77:
        raise ValueError("Check the single-player tables and animation group size")
    for style in (4, 5):
        for move, (anim, *_) in enumerate(data):
            if not move:
                continue
            idx = symbols.index(anim)
            if first <= idx <= last:
                anim = symbols[idx + stride * (style - 1)]
            if move == 1:
                anim = "BOTH_SABERDESANN_STANCE" if style == 4 else "BOTH_SABERTAVION_STANCE"
            for table in tables:
                yield '{%d, %s, %d, "%s"}' % (style, anim, table[anim], anim)


# Both games derive elapsed time from frame count times absolute frame interval.
# Supply that length to each calculation. This isolates the power curves from
# the model-specific animation lookup, blade trace geometry and damage scaling.
FIXTURE = r"""
#include <stdio.h>
#define QINLINE
#define MAX_SABERS 2
typedef int qboolean;
typedef int animNumber_t;
enum { SS_FAST=1, SS_MEDIUM, SS_STRONG, SS_DESANN, SS_TAVION, SS_DUAL, SS_STAFF };
enum { FORCE_LEVEL_0, FORCE_LEVEL_1, FORCE_LEVEL_2, FORCE_LEVEL_3, FORCE_LEVEL_4, FORCE_LEVEL_5 };
enum { SABER_SINGLE, SABER_LANCE, SABER_TRIDENT };
typedef struct { int type; } saberInfo_t;
typedef struct {
    int clientNum, torsoAnim, torsoAnimTimer, torsoTimer, saberAnimLevel;
    struct { int saberAnimLevel; } fd;
    saberInfo_t saber[2];
} playerState_t;
typedef struct {
    playerState_t ps;
    saberInfo_t saber[2];
    struct { int animFileIndex; } clientInfo;
} gclient_t;
typedef struct { gclient_t *client; } gentity_t;
static gclient_t cl;
static gentity_t g_entities[] = {{&cl}};
static int length;
static int PM_AnimLength(int index, animNumber_t anim) {
    (void)index;
    (void)anim;
    return length;
}
static int G_SaberAttackLength(gentity_t *ent) {
    (void)ent;
    return length;
}
"""

DRIVER = r"""
int main(void) {
    size_t i;
    int seen = 0;
    playerState_t *ps = &cl.ps;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        int hit, t;
        ps->saberAnimLevel = ps->fd.saberAnimLevel = cases[i].style;
        ps->torsoAnim = cases[i].anim;
        if (BG_AnimForgeBase(ps->torsoAnim) != ps->torsoAnim) {
            fprintf(stderr, "Stock slot remapped: %s\n", cases[i].name);
            return 1;
        }
        length = cases[i].ms;
        for (hit = 0; hit < 2; ++hit) {
            for (t = 0; t <= length; ++t) {
                int sp, mp;
                ps->torsoAnimTimer = ps->torsoTimer = t;
                sp = PM_PowerLevelForSaberAnim(ps, 0);
                mp = G_PowerLevelForSaberAnim(&g_entities[0], 0, hit);
                if (sp != mp) {
                    fprintf(stderr, "Style %d, %s, %d ms left, hit %d, SP %d, MP %d\n",
                            cases[i].style, cases[i].name, t, hit, sp, mp);
                    return 1;
                }
                ++seen;
            }
        }
    }
    printf("%d animation power comparisons passed\n", seen);
    return 0;
}
"""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--openjk", type=Path, required=True, help="Local OpenJK checkout")
    args = parser.parse_args()
    sp = read(args.openjk / "code/game/bg_panimate.cpp")
    mp = read(GAME / "w_saber.c")
    symbols = animations()
    compile_test("\n".join([
        FIXTURE,
        "enum {" + ",\n".join(symbols) + "};",
        required(r"(?m)^(#define\s+SABER_ANIM_GROUP_SIZE[^\r\n]+)", read(GAME / "anims.h")),
        function(read(GAME / "bg_saber.c"), "BG_AnimForgeBase"),
        function(sp, "PM_PowerLevelForSaberAnim"),
        function(mp, "G_PowerLevelForSaberAnim"),
        "static const struct { int style, anim, ms; const char *name; } cases[] = {",
        ",\n".join(samples(sp, symbols)),
        "};",
        DRIVER,
    ]))


if __name__ == "__main__":
    main()
