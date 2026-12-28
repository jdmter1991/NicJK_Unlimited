"""Exercise campaign cleanup, SWTOR stowing and the optional Quake attachment check."""

from check_restore import ROOT, compile_test


def main():
    source = (ROOT / "codemp/cgame/cg_players.c").read_text(encoding="latin-1")
    start = source.index("static qboolean powerHiltsOff[")
    # Take the state and the function separately. A nearby implementation
    # include belongs to the Quake adapter, tested with its own imports below.
    helper = source.index("static void CG_HiltsInHands(", start)
    end = source.index("\n}", helper) + 2
    state = source[start:source.index(";", start) + 1]
    hilts = state + "\n" + source[helper:end]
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
""" + hilts + r"""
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
    check_quake_hilts(source, hilts)


def check_quake_hilts(source, hilts):
    """Compile the real call site, including both guards around the Quake check."""
    start = source.index("CG_HiltsInHands( cent, thrown || saberAway")
    stop = source.index("if ( saberAway )", start)
    adapter = (ROOT / "codemp/cgame/cg_quake_hilt.inc").read_text(encoding="latin-1")
    body = adapter[adapter.index("static void CGQ_CheckHilt("):]
    compile_test(r"""
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define Q_stricmp strcmp
enum { qfalse, qtrue, MAX_CLIENTS = 2, MAX_SABERS = 2, MAX_GENTITIES = 8, MAX_QPATH = 64,
       WP_NONE = 0, WP_SABER = 3, ET_PLAYER = 1, EF_DEAD = 1 };
typedef int qboolean;
typedef struct { int number, eType, eFlags, weapon, saberInFlight; } state_t;
typedef struct {
    state_t currentState;
    int torsoBolt, weapon;
    void *ghoul2, *ghoul2weapon;
} centity_t;
typedef struct {
    struct { char model[64]; } saber[2];
    void *ghoul2Weapons[2];
    char saberName[64];
} clientInfo_t;
typedef struct { const char *part[3]; } model_t;
static struct { int time, clientNum; } cg;
static int enabled, classic, repairs, restores;
static model_t fallback = {{"fallback"}};
static int CGQ_Active(void) { return enabled; }
static int CGQ_Classic(void) { return classic; }
static void *CG_G2WeaponInstance(centity_t *cent, int weapon) {
    (void)cent;
    assert(weapon == WP_SABER);
    return &fallback;
}
static int has(void **p, int index) { return *p && ((model_t *)*p)->part[index]; }
static void drop(void **p, int index) {
    assert(index == 1 || index == 2);
    ((model_t *)*p)->part[index] = NULL;
}
static void surface(void *p, int surf, int index, char *out) {
    const char *name = ((model_t *)p)->part[index];
    assert(name && !surf && strlen(name) < MAX_QPATH);
    memcpy(out, name, strlen(name)+1);
}
static void copy(void *src, int from, void *target, int to) {
    assert(from == 0 && to == 1);
    ((model_t *)target)->part[to] = ((model_t *)src)->part[from];
    ++repairs;
}
static void cvar(const char *name, char *out, int size) {
    (void)name;
    assert(size > 1);
    out[0] = 0;
}
static void diagnostic(const char *fmt, ...) { (void)fmt; assert(0); }
static struct imports {
    int (*G2API_HasGhoul2ModelOnIndex)(void **, int);
    void (*G2API_RemoveGhoul2Model)(void **, int);
    void (*G2API_GetSurfaceName)(void *, int, int, char *);
    void (*G2API_CopySpecificGhoul2Model)(void *, int, void *, int);
    void (*Cvar_VariableStringBuffer)(const char *, char *, int);
    void (*Print)(const char *, ...);
} api = {has, drop, surface, copy, cvar, diagnostic}, *trap = &api;
static void CG_CopyG2WeaponInstance(centity_t *cent, int weapon, void *p) {
    model_t *g = p;
    assert(cent->ghoul2 == p && weapon == WP_SABER);
    g->part[1] = "selected";
    g->part[2] = "offhand";
    ++restores;
}
""" + hilts + "\n" + body + r"""
static void update(centity_t *cent, clientInfo_t *ci, int thrown, int saberAway) {
    """ + source[start:stop] + r"""
}
int main(void) {
    model_t model = {{"body", "other", "offhand"}}, chosen = {{"selected"}}, changed = {{"second"}};
    centity_t c = {0};
    clientInfo_t ci = {0};
    int i;
    c.ghoul2 = &model;
    c.currentState.eType = ET_PLAYER;
    c.currentState.weapon = WP_SABER;
    ci.saber[0].model[0] = 'x';
    ci.ghoul2Weapons[0] = &chosen;
    for (i = 0; i < 128; ++i) {
        enabled = !!(i & 1);
        classic = !!(i & 2);
        c.currentState.eFlags = (i & 4) ? EF_DEAD : 0;
        c.currentState.saberInFlight = i & 8;
        c.torsoBolt = i & 16;
        c.currentState.weapon = i & 32 ? WP_NONE : WP_SABER;
        c.currentState.eType = i & 64 ? 0 : ET_PLAYER;
        if (i != 1) update(&c, &ci, 0, 0);
        assert(!repairs && !restores && !strcmp(model.part[1], "other"));
    }
    enabled = 1;
    classic = c.currentState.eFlags = c.currentState.saberInFlight = c.torsoBolt = 0;
    c.currentState.weapon = WP_SABER;
    c.currentState.eType = ET_PLAYER;
    update(&c, &ci, 0, 0);
    assert(repairs == 1 && c.ghoul2weapon == &chosen && c.weapon == WP_SABER);
    assert(!strcmp(model.part[1], "selected") && !strcmp(model.part[2], "offhand"));
    model.part[1] = "other";
    cg.time = 399;
    update(&c, &ci, 0, 0);
    assert(repairs == 1);
    cg.time = 400;
    update(&c, &ci, 0, 0);
    assert(repairs == 2 && !strcmp(model.part[1], "selected"));
    for (i = 0; i < 2; ++i) {
        int f;
        for (f = 0; f < 120; ++f) {
            cg.time += 17;
            update(&c, &ci, i, !i);
            assert(!model.part[1] && !model.part[2] && repairs == 2 && restores == i);
        }
        update(&c, &ci, 0, 0);
        update(&c, &ci, 0, 0);
        assert(restores == i + 1 && repairs == 2);
    }
    ci.ghoul2Weapons[0] = &changed;
    update(&c, &ci, 0, 0);
    assert(repairs == 3 && !strcmp(model.part[1], "second"));
    ci.ghoul2Weapons[0] = NULL;
    update(&c, &ci, 0, 0);
    assert(repairs == 4 && !strcmp(model.part[1], "fallback"));
    assert(!strcmp(model.part[2], "offhand"));
    puts("Passed 127 exclusion cases, 240 hidden frames, restore, refresh and fallback.");
    return 0;
}
""")


if __name__ == "__main__":
    main()
