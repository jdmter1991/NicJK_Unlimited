"""Exercise the actual client layer, root and cape clocks without requiring a graphics device."""
from check_restore import ROOT, compile_test


def main():
    src = (ROOT / "codemp/cgame/cg_rots.c").read_text(encoding="latin-1")
    clocks = (ROOT / "codemp/game/bg_rots_pose.h").read_text(encoding="latin-1")
    clocks = clocks.split('#include "bg_rots.h"', 1)[1]

    def function(signature):
        start = src.index("static " + signature + "(")
        return src[start:src.index("\n}", start) + 2]

    functions = "\n".join(function(f) for f in (
        "void Bone_PlayAt", "void Bone_Play", "void Layer_Set", "void Cape_Set", "int Pose_Set"
    ))
    compile_test(r"""
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef int qboolean;
enum {
    qfalse, qtrue, ROTS_TICKS=60, ROTS_NONE=65535, ROTSL_CLIPS=0,
    TWIN_STAYS=1000, PERS_SPAWN_COUNT=0, ROTSQ_IDLE=0,
    BONE_ANIM_OVERRIDE_FREEZE=1, BONE_ANIM_BLEND=2
};
#define STANDS_STILL 0.0001f
""" + clocks + r"""
typedef struct { int number; } state_t;
typedef struct { void *ghoul2; state_t currentState; } centity_t;
typedef struct { int first, count, ticks; } rotsRigClip_t;
typedef struct { rotsRigClip_t clips[3]; } rotsRig_t;
typedef struct { int clip, starts, head, blend; float speed, frame; } rotsLayer_t;
typedef struct { int cape, capeFromEnd, seq; } rotsSlot_t;
typedef struct { int slot; float frame, blendLeft; } shown_t;
typedef struct { char cape[8]; } rotsBody_t;
typedef struct { int name; } name_t;
typedef struct { int flags[1]; } flags_t;
typedef struct { int num[1]; name_t clips[3]; flags_t seqs[1]; } rotsData_t;
static struct { int time; struct { int commandTime, clientNum, persistant[1]; } predictedPlayerState; } cg;
static struct { qboolean localServer; } cgs;
static struct {
    rotsPoseHistory_t root;
    int layered, layer, layerEnds, pose, capePose;
    const char *cape;
} drawn[2];
static struct { void *ghoul2, *of; int asked; const rotsBody_t *wears; } twins[2];
static const rotsBody_t body = { "cloth" };
#define ROTS_STRING(data, name) (name)
#define CG_RotsCape(...) ((void)0)
static const rotsBody_t *Body_Of(centity_t *ent, int active) {
    assert(ent && active); return &body;
}
static void Twin_Free(int n) { assert(n < 2); twins[n].ghoul2 = NULL; }
static const rotsRigClip_t *BG_RotsRigClip(const rotsRig_t *rig, int name) {
    assert(name >= 0 && name < 3); return &rig->clips[name];
}
static float BG_RotsRigSpeed(const rotsRig_t *rig, const rotsRigClip_t *clip, float speed) {
    assert(rig && clip); return speed;
}
static float BG_RotsRigFrame(const rotsRig_t *rig, const rotsRigClip_t *clip, float frame) {
    assert(rig && clip); return clip->first + frame;
}
static int total, failures;
static struct { int count, first, time, duration; float frame; } last[4];
static void record(void *bodyPtr, int index, const char *name, int first, int end,
                   int flags, float speed, int time, float frame, int msec) {
    int i = !strcmp(name, "model_root") ? 0 : !strcmp(name, "spine1_g") ? 1 :
        !strcmp(name, "neck_g") ? 2 : !strcmp(name, "cloth") ? 3 : -1;
    assert(i >= 0 && bodyPtr && !index && end != first && speed != 0.0f);
    assert((flags & BONE_ANIM_OVERRIDE_FREEZE) && !!(flags & BONE_ANIM_BLEND) == !!msec);
    last[i].count++;
    last[i].first = first;
    last[i].time = time;
    last[i].duration = msec;
    last[i].frame = frame;
}
static const struct {
    void (*G2API_SetBoneAnim)(void *, int, const char *, int, int, int, float, int, float, int);
} imports = { record }, *trap = &imports;

""" + functions + r"""
static void expect(int id, int count, int first, int time, int duration) {
    total++;
    if (last[id].count != count || (count && (last[id].first != first ||
        last[id].time != time || last[id].duration != duration))) {
        if (++failures <= 5) printf("Bone %d got %d,%d,%d,%d expected %d,%d,%d,%d\n",
            id, last[id].count, last[id].first, last[id].time, last[id].duration, count, first, time, duration);
    }
}
static void test(int delay, int mine, int local, int twin, int cape) {
    static const rotsRig_t rig = { { {10,32,32}, {50,36,36}, {100,28,28} } };
    static const rotsData_t data = { {3}, { {0}, {1}, {2} }, { { {0} } } };
    int id = mine ? 0 : 1, copies = twin ? 2 : 1, capeFirst = cape ? 100 : 10;
    int t = mine && local ? 1000 : 1000 + delay;
    int base, ghost, i;
    centity_t entity = { &base, {0} };
    rotsSlot_t slot = { ROTS_NONE, 0, 0 };
    shown_t shown = { 1, 4.0f, 0.0f };
    rotsLayer_t layer = { -1, 1, 0, 0, 1.0f, 3.0f };
    entity.currentState.number = id;
    if (cape) { slot.cape = 2; slot.capeFromEnd = 1; }
    memset(drawn, 0, sizeof(drawn));
    memset(twins, 0, sizeof(twins));
    memset(&cg, 0, sizeof(cg));
    cgs.localServer = local;
    if (twin) {
        twins[id].ghoul2 = &ghost;
        twins[id].of = entity.ghoul2;
        twins[id].wears = &body;
        twins[id].asked = 1000;
    }
#define DRAW(at) do { \
    cg.time = (at) + delay; cg.predictedPlayerState.commandTime = (at); \
    memset(last, 0, sizeof(last)); \
    Pose_Set(&entity, &rig, &rig.clips[0], &shown, 1.0f, &data, &slot, &layer); \
} while (0)
    DRAW(950);
    expect(0, copies, 10, t-50, 0);
    expect(1, 0, 0, 0, 0);
    expect(2, 0, 0, 0, 0);
    expect(3, copies, capeFirst, t-50, 0);
    assert(last[3].frame == (cape ? 123.0f : 14.0f));
    layer.clip = 1;
    DRAW(960);
    expect(1, 2*copies, 50, 960+delay, 0);
    expect(2, 2*copies, 10, t-40, 0);
    layer.clip = -1;
    DRAW(970);
    expect(1, copies, 10, 970+delay, 0);
    shown.slot++;
    shown.blendLeft = 3.0f;
    DRAW(1000);
    for (i = 0; i < 4; ++i) expect(i, copies, i == 3 ? capeFirst : 10, t, 50);
    DRAW(1025);
    for (i = 0; i < 4; ++i) expect(i, 0, 0, 0, 0);
    DRAW(1050);
    for (i = 0; i < 4; ++i) expect(i, copies, i == 3 ? capeFirst : 10, t+50, 0);
    shown.blendLeft = 0.0f;
    layer.clip = 1;
    layer.head = 1;
    layer.starts++;
    layer.blend = 3;
    DRAW(1060);
    for (i = 1; i < 3; ++i) expect(i, copies, 50, 1060+delay, 50);
    if (mine) {
        cg.predictedPlayerState.persistant[0]++;
        layer.clip = -1;
        DRAW(1076);
        for (i = 0; i < 4; ++i) expect(i, copies, i == 3 ? capeFirst : 10, t+76, 0);
    }
#undef DRAW
}
int main(void) {
    static const int delay[] = {0, 8, 11, 16, 25, 33, 50, 100};
    int i, j;
    for (i=0; i<8; ++i) for (j=0; j<16; ++j)
        test(delay[i], j&1, (j>>1)&1, (j>>2)&1, (j>>3)&1);
    printf("%d failed out of %d checks across 128 combinations\n", failures, total);
    return failures != 0;
}
""")


if __name__ == "__main__":
    main()
