"""Check the real transition, hold and slow-fall functions without launching the game."""
import argparse
from pathlib import Path
import re

from check_restore import GAME, compile_test, extract


def read(path):
    return re.sub(r"//[^\n]*|/\*.*?\*/", "", path.read_text(encoding="latin-1"), flags=re.S)


def required(pattern, source):
    match = re.search(pattern, source, re.S)
    if not match:
        raise ValueError(f"Unrecognized source layout for {pattern}")
    return match[1]


def moves(source):
    table = required(r"\bsaberMoveData\s*\[.*?\]\s*=\s*\{(.*?)\}\s*;", source)
    # Ignore the client-only JA+ compatibility entries after the shared server rows.
    table = table.split("#ifdef _CGAME", 1)[0]
    rows = re.findall(r'\{\s*"[^"]+"\s*,\s*(BOTH_\w+)\s*,([^}]+)\}', table)
    return [(anim, *[field.strip() for field in data.split(",")]) for anim, data in rows]


def edges(source):
    return required(r"\btransitionMove\s*\[\s*Q_NUM_QUADS\s*\]\s*"
                    r"\[\s*Q_NUM_QUADS\s*\]\s*=\s*(\{.*?\})\s*;", source)


def compare_reference(path, names, data, arcs):
    reference = read(path / "code/game/bg_panimate.cpp")
    names_sp = re.findall(r"\bLS_\w+", edges(reference))
    if len(names_sp) != 64 or names_sp != re.findall(r"\bLS_\w+", arcs):
        raise ValueError("Transition table differs from JA SP")
    original = moves(reference)
    aligned = [(name, fields) for name, fields in zip(names, data)
               if name != "LS_A1_SPECIAL_YODA"]
    if len(original) != len(aligned):
        raise ValueError("Unexpected number of SP moves")
    for (name, actual), expected in zip(aligned, original):
        if name in ("LS_SWOOP_ATTACK_RIGHT", "LS_SWOOP_ATTACK_LEFT"):
            # Multiplayer uses a tighter vehicle block. Check all remaining fields.
            expected = (*expected[:5], "BLK_TIGHT", *expected[6:])
        if actual != expected:
            raise ValueError(f"{name} differs from JA SP\n{actual}\n{expected}")
    print(f"Compared {len(aligned)} move definitions and the transition table with JA SP")


# Resolve a transition with an open chain. Exercise the cap separately.
CHECKS = r"""
static int capped;
static int PM_SaberKataDone(int current, int next) {
    (void)current;
    (void)next;
    return capped;
}
"""
DRIVER = r"""
static void check_pair(int from, int to) {
    int a = saberMoveData[from].endQuad;
    int b = saberMoveData[to].startQuad;
    int actual = PM_SaberAnimTransitionAnim(from, to);
    int expected = LS_NONE;
    int i;
    if (a == b) {
        expected = to;
    } else {
        /* No bottom-to-side arcs exist. JA reuses the bottom corner. */
        if (a == Q_B) a = (b == Q_BR) ? Q_BL : Q_BR;
        for (i = LS_T1_BR__R; i <= LS_T1_BL__L; ++i) {
            if (saberMoveData[i].startQuad == a && saberMoveData[i].endQuad == b) {
                assert(expected == LS_NONE);
                expected = i;
            }
        }
    }
    assert(expected != LS_NONE && actual == expected);
}

int main(void) {
    int i, j, frames, lerp, hold, rate, times = 0;
    for (i = LS_A_TL2BR; i <= LS_A_T2B; ++i) {
        int start = LS_S_TL2BR + i - LS_A_TL2BR;
        assert(PM_SaberAnimTransitionAnim(LS_READY, i) == start);
        for (j = LS_A_TL2BR; j <= LS_A_T2B; ++j) check_pair(j, i);
        for (j = LS_D1_BR; j <= LS_D1_B_; ++j) check_pair(j, i);
        capped = 1;
        assert(PM_SaberAnimTransitionAnim(i, i) == LS_R_TL2BR + i - LS_A_TL2BR);
        capped = 0;
    }
    for (frames = 1; frames <= 96; ++frames) {
        for (lerp = -50; lerp <= 50; ++lerp) {
            if (!lerp) continue;
            for (hold = 0; hold <= 1; ++hold) {
                for (rate = 2; rate <= 4; ++rate) {
                    const animation_t anim = {frames, lerp};
                    int expected = (frames - 1) * abs(lerp) * 2 / rate;
                    if (hold && rate == 2) --expected;
                    if (expected <= 0) expected = abs(lerp);
                    assert(BG_SingleStyleHoldTime(&anim, hold * SETANIM_FLAG_HOLDLESS,
                                                  rate * 0.5f) == expected);
                    ++times;
                }
            }
        }
    }
    printf("7 starts, 49 cut pairs, 56 deflection pairs, 7 capped repeats and %d hold cases passed\n", times);
    return 0;
}
"""


FALL_TYPES = r"""
#include <assert.h>
#include <stdio.h>
typedef int qboolean;
enum { qfalse, qtrue };
enum { SS_FAST = 1, SS_MEDIUM, SS_STRONG, SS_DESANN, SS_TAVION, SS_DUAL, SS_STAFF };
enum { PM_NORMAL, PM_DEAD, WP_SABER, WP_BLASTER, MAX_CLIENTS = 32, ENTITYNUM_NONE = 2047 };
enum { BOTH_JUMP1, BOTH_FORCELEAP2_T__B_, BOTH_JUMPFLIPSTABDOWN, BOTH_JUMPFLIPSLASHDOWN1,
       BOTH_ARIAL_RIGHT, BOTH_CARTWHEEL_LEFT, BOTH_FORCELONGLEAP_START, BOTH_FORCELONGLEAP_ATTACK,
       BOTH_ARIAL_LEFT, BOTH_A7_KICK_F_AIR, BOTH_WALL_RUN_LEFT, BOTH_WALL_RUN_RIGHT };
#define STAT_RACEMODE 0
#define EF2_SABER_SLOW_FALL (1 << 8)
#define EF2_HELD_BY_MONSTER 1
#define IsJaPRO() compatible
#define JK2SABER() native
static int compatible, native;
typedef struct {
    struct { int saberAnimLevel, saberAnimLevelBase; } fd;
    int legsAnim, legsTimer, groundEntityNum, clientNum, pm_type, weapon;
    int saberHolstered, saberInFlight, m_iVehicleNum, eFlags2, stats[1];
} playerState_t;
static playerState_t state;
static struct movement { playerState_t *ps; } movement = {&state};
static struct movement *pm = &movement;
"""

FALL_TEST = r"""
int main(void) {
    int style, anim, mode, count = 0;
    for (style = SS_FAST; style <= SS_STAFF; ++style) {
        for (anim = BOTH_JUMP1; anim <= BOTH_WALL_RUN_RIGHT; ++anim) {
            for (mode = 0; mode < 13; ++mode) {
                int wall = anim == BOTH_WALL_RUN_LEFT || anim == BOTH_WALL_RUN_RIGHT;
                int shared = anim == BOTH_ARIAL_RIGHT || anim == BOTH_CARTWHEEL_LEFT ||
                    anim == BOTH_FORCELONGLEAP_START || anim == BOTH_FORCELONGLEAP_ATTACK;
                int desann = style == SS_DESANN && (shared || anim == BOTH_FORCELEAP2_T__B_);
                int tavion = style == SS_TAVION && (shared || anim == BOTH_JUMPFLIPSTABDOWN ||
                                                    anim == BOTH_JUMPFLIPSLASHDOWN1);
                int expect = wall ? mode != 12 : (mode == 0 || mode == 12) && (desann || tavion);
                state.eFlags2 = 0;
                state.fd.saberAnimLevel = style;
                state.fd.saberAnimLevelBase = mode == 1 ? SS_STAFF : style;
                state.legsAnim = anim;
                state.groundEntityNum = mode == 2 ? 0 : ENTITYNUM_NONE;
                state.clientNum = mode == 3 ? MAX_CLIENTS : 0;
                state.pm_type = mode == 4 ? PM_DEAD : PM_NORMAL;
                state.weapon = mode == 5 ? WP_BLASTER : WP_SABER;
                state.saberHolstered = mode == 6;
                state.saberInFlight = mode == 7;
                state.m_iVehicleNum = mode == 8;
                state.stats[STAT_RACEMODE] = mode == 9;
                compatible = mode != 10;
                native = mode == 11;
                state.legsTimer = mode == 12 ? 500 : 501;
                assert(PM_DoSlowFall() == expect);
                ++count;
                if (!wall && expect) {
                    state.legsAnim = BOTH_JUMP1;
                    assert(PM_DoSlowFall());
                    state.groundEntityNum = 0;
                    assert(!PM_DoSlowFall());
                    state.groundEntityNum = ENTITYNUM_NONE;
                    assert(!PM_DoSlowFall());
                    count += 3;
                }
                /* A kick can start its own jump, or be played during an ordinary jump. */
                state.eFlags2 = EF2_SABER_SLOW_FALL;
                state.legsAnim = BOTH_A7_KICK_F_AIR;
                assert(PM_DoSlowFall() == ((mode == 0 || mode == 12) &&
                                          (style == SS_DESANN || style == SS_TAVION)));
                if (mode == 3 || mode == 10) {
                    /* NPC props and unrelated server implementations own their own flags. */
                    assert(state.eFlags2 == EF2_SABER_SLOW_FALL);
                }
                ++count;
                state.eFlags2 = EF2_SABER_SLOW_FALL | EF2_HELD_BY_MONSTER;
                assert(!PM_DoSlowFall());
                assert(state.eFlags2 & EF2_HELD_BY_MONSTER);
                ++count;
            }
        }
    }
    printf("%d slow-fall checks passed\n", count);
    return 0;
}
"""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--openjk", type=Path, help="Optional path to a local OpenJK source tree")
    args = parser.parse_args()
    header = read(GAME / "bg_public.h")
    saber = GAME / "bg_saber.c"
    source = read(saber)
    shared = required(r"LS_INVALID\s*=\s*-1,(.*?)LS_MOVE_MAX", header).split("#ifdef _CGAME", 1)[0]
    names = re.findall(r"\bLS_\w+", shared)
    quads = required(r"(Q_BR\s*,\s*Q_R\s*,.*?Q_NUM_QUADS)", header)
    holdless = required(r"#define\s+SETANIM_FLAG_HOLDLESS\s+(\d+)", header)
    data = moves(source)
    arcs = edges(source)
    if len(data) != len(names) or any(len(row) != 9 for row in data):
        raise ValueError("Move definitions and enumeration do not align")
    # Newer branches also expose JA+ and Alora moves after the shared JA set.
    end = names.index("LS_REFLECT_LL") + 1
    if end != 163:
        raise ValueError("Shared JA move set changed")
    if args.openjk:
        compare_reference(args.openjk, names[:end], data[:end], arcs)
    quadrants = ",\n".join("{" + row[1] + ", " + row[2] + "}" for row in data)
    compile_test("\n".join([
        "#include <stdlib.h>\n#include <assert.h>\n#include <stdio.h>",
        "enum {" + ", ".join(names) + ", LS_MOVE_MAX};",
        "enum {" + quads + "};",
        "#define SETANIM_FLAG_HOLDLESS " + holdless,
        "typedef struct { int numFrames, frameLerp; } animation_t;",
        "static struct { int startQuad, endQuad; } saberMoveData[] = {" + quadrants + "};",
        "static int transitionMove[Q_NUM_QUADS][Q_NUM_QUADS] = " + arcs + ";",
        CHECKS,
        extract(saber, "PM_SaberAnimTransitionAnim"),
        extract(GAME / "bg_panimate.c", "BG_SingleStyleHoldTime"),
        DRIVER,
    ]))
    compile_test("\n".join([
        FALL_TYPES,
        extract(GAME / "bg_pmove.c", "PM_DoSlowFall"),
        FALL_TEST,
    ]))


if __name__ == "__main__":
    main()
