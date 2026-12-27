"""Exercise the actual campaign weapon cleanup together with SWTOR hilt removal."""

from check_restore import ROOT, compile_test


def main():
    source = (ROOT / "codemp/cgame/cg_players.c").read_text(encoding="latin-1")
    start = source.index("static qboolean powerHiltsOff[")
    end = source.index("\n}", source.index("static void CG_HiltsInHands(", start)) + 2
    update = source.index("g2HasWeapon = trap->G2API_HasGhoul2ModelOnIndex", source.index("void CG_Player(", end))
    stop = source.index("if (cent->torsoBolt", update)
    compile_test(r"""
#include <assert.h>
#include <stdio.h>
#include <string.h>
enum { qfalse, qtrue, MAX_SABERS = 2, MAX_GENTITIES = 8, WP_NONE = 0, WP_SABER = 3,
       GT_SINGLE_PLAYER = 5, CLASS_VEHICLE = 12, ET_NPC = 16, EF_DEAD = 1 };
typedef int qboolean;
typedef struct { int number, eType, weapon, NPC_class, eFlags, legsAnim; } state_t;
typedef struct {
    state_t currentState;
    int localAnimIndex, weapon, ghoul2;
    void *ghoul2weapon;
} centity_t;
static struct { int gametype; } cgs;
static int camera, copies;
static int CG_CampaignCameraOn(void) { return camera; }
static int BG_CinematicAnim(int i, int anim) { (void)i; return anim; }
static int has(int *g, int index) { return (*g & (1 << index)) != 0; }
static void remove_model(int *g, int index) {
    assert(index == 1 || index == 2);
    *g &= ~(1 << index);
}
static struct imports {
    int (*G2API_HasGhoul2ModelOnIndex)(int *, int);
    void (*G2API_RemoveGhoul2Model)(int *, int);
} api = {has, remove_model}, *trap = &api;
static void CG_CopyG2WeaponInstance(centity_t *cent, int weapon, int g) {
    assert(weapon == WP_SABER && (g & 1));
    cent->ghoul2 |= 6;
    ++copies;
}
""" + source[start:end] + r"""
static void refresh(centity_t *cent) {
    qboolean g2HasWeapon;
    """ + source[update:stop] + r"""
}
static centity_t equipped(int number) {
    centity_t ent;
    memset(&ent, 0, sizeof(ent));
    ent.currentState.number = number;
    ent.weapon = ent.currentState.weapon = WP_SABER;
    ent.ghoul2 = 7; /* body plus both hilts */
    ent.ghoul2weapon = &api;
    return ent;
}
int main(void) {
    centity_t a = equipped(0), b = equipped(1);
    int flags, frames, mask;
    CG_HiltsInHands(&a, qfalse);
    for (frames = 0; frames < 120; ++frames) {
        refresh(&a);
        assert(a.ghoul2 == 1 && a.weapon == WP_SABER && a.ghoul2weapon == &api);
        CG_HiltsInHands(&a, qfalse);
    }
    b.ghoul2 = 1;
    refresh(&b);
    assert(b.weapon == WP_NONE && !b.ghoul2weapon);
    assert(copies == 0);
    CG_HiltsInHands(&a, qtrue);
    CG_HiltsInHands(&a, qtrue);
    assert(a.ghoul2 == 7 && copies == 1);
    a.ghoul2 = 1;
    refresh(&a);
    assert(!a.weapon && !a.ghoul2weapon);
    a = equipped(0);
    CG_HiltsInHands(&a, qfalse);
    a.currentState.weapon = WP_NONE;
    refresh(&a);
    assert(!a.weapon && !a.ghoul2weapon);
    a.currentState.weapon = WP_SABER;
    a.weapon = 2;
    refresh(&a);
    assert(!a.weapon);
    for (flags = 0; flags < 128; ++flags) {
        int cleanup = !(flags & 31) && (flags & 96);
        cgs.gametype = flags & 1 ? 0 : GT_SINGLE_PLAYER;
        camera = flags & 32;
        for (mask = 0; mask < 4; ++mask) {
            b = equipped(2);
            b.currentState.eType = flags & 2 ? 0 : ET_NPC;
            b.currentState.weapon = flags & 4 ? WP_SABER : WP_NONE;
            b.currentState.NPC_class = flags & 8 ? CLASS_VEHICLE : 0;
            b.currentState.eFlags = flags & 16 ? EF_DEAD : 0;
            b.currentState.legsAnim = flags & 64;
            b.ghoul2 = 1 | (mask << 1);
            if (!(mask & 1)) b.ghoul2weapon = NULL;
            refresh(&b);
            assert(b.ghoul2 == (cleanup ? 1 : (1 | (mask << 1))));
            assert(b.weapon == (cleanup || !(mask & 1) ? WP_NONE : WP_SABER));
        }
    }
    printf("Passed 512 cinematic equipment cases, 120 hidden frames, one restore and independent weapon changes.\n");
    return 0;
}
""")


if __name__ == "__main__":
    main()
