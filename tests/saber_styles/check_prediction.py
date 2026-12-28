"""Verify native ROTS prediction across a respawn, teleport and regular corrections."""
from check_restore import ROOT, compile_test, extract


def main():
    source = ROOT / "codemp/cgame/cg_rots.c"
    raw = source.read_text(encoding="latin-1")
    start = raw.index("static void Own_ForgetCommands(")
    forget = raw[start:raw.index("\n}", start) + 2]
    start = raw.index("static float Glide(")
    glide = raw[start:raw.index("\n}", start) + 2]
    compile_test(r"""
#include <stdio.h>
#include <string.h>
typedef float vec3_t[3];
typedef int rotsData_t, rotsCompare_t;
enum {qtrue=1, PERS_SPAWN_COUNT=0, STAT_HEALTH=0, ROTS_WIRE_FIRST=0,
      KEPT=4, ROTSCMP_REBUILD=0, ROTSCMP_SAME=1, ROTSCMP_CORRECT=2};
#define VectorClear(a) memset(a,0,sizeof(a))
typedef struct { int clientNum, commandTime, persistant[1], stats[1], ammo[1], native; } playerState_t;
typedef struct { int cls, dead; float yaw, yawBefore, stickYaw, wantYaw, health; } sim_t;
typedef struct { int time, mover; sim_t sim; } keptState_t;
typedef struct { int *rots, tracemask; } pmove_t;
static struct { int time, thisFrameTeleport, predictedErrorTime; playerState_t predictedPlayerState; vec3_t predictedError; } cg;
static struct { int integer; float value; } cg_showMiss, cg_errorDecay;
static struct { int spawn, on, drawnTime, mover, pm; float yawError; sim_t sim; } own;
static struct { keptState_t *kept; } files;
static struct { void (*Print)(const char*,...); } *trap;
static int cg_entities[1], reply, testClass, enabled, failures;
static rotsData_t data;
static const rotsData_t *Data(void) { return enabled ? &data : NULL; }
static void Own_Rebuild(const rotsData_t *d, const playerState_t *p, int c) {
    (void)d;
    own.spawn = p->persistant[0];
    own.sim.cls = c;
    own.sim.yaw = 75;
}
#define BG_IsRots(ps) ((ps)->native)
#define Class_Of(ent) ((void)(ent),testClass)
#define Own_Prepare(d,t) ((void)0)
#define BG_RotsCompare(d,s,w) reply
#define BG_RotsCorrect(d,s,w) ((void)0)
#define Own_Velocity(p,k) ((void)0)
#define Own_Layer(p) ((void)0)
#define BG_RotsReadShow(d,s,w) ((void)0)
#define CG_RotsKeepPrediction() ((void)0)
""" + forget + "\n" + extract(source, "CG_RotsSetPrediction") + "\n" + glide + "\n"
        + extract(source, "CG_RotsGlide") + r"""
static void example(int mode, int fresh, int teleport, int how) {
    keptState_t ring[KEPT] = {0};
    pmove_t move = {0};
    vec3_t x = {11,12,13};
    const int reset = fresh || teleport;
    memset(&own,0,sizeof(own));
    memset(&cg,0,sizeof(cg));
    enabled=mode!=2;
    testClass=mode==3 ? -1 : 0;
    reply=how;
    files.kept=ring;
    ring[2].time = 10;
    ring[2].sim.yaw=75;
    own.spawn=5;
    own.yawError=28;
    own.drawnTime=1000;
    cg.predictedPlayerState.native = mode!=1;
    cg.predictedPlayerState.persistant[0]=5+fresh;
    cg.predictedPlayerState.commandTime=10;
    cg.thisFrameTeleport=teleport;
    cg.predictedError[0]=250;
    cg.predictedError[1]=-10;
    cg.predictedError[2]=30;
    cg.predictedErrorTime=1000;
    cg.time=1050;
    cg_errorDecay.value=100;
    CG_RotsSetPrediction(&move);
    if (mode) {
        if (move.rots || cg.predictedError[0]!=250 || cg.predictedErrorTime!=1000 ||
            own.drawnTime!=1000 || own.on || cg.thisFrameTeleport!=teleport) failures++;
        return;
    }
    if (!move.rots || !own.on || own.spawn!=5+fresh || cg.thisFrameTeleport!=reset) failures++;
    // A render can follow immediately, before the next pending user command.
    CG_RotsGlide(x);
    if (reset) {
        if (x[0]!=11 || x[1]!=12 || x[2]!=13 || own.yawError || own.drawnTime ||
            own.sim.wantYaw!=75 || own.sim.stickYaw!=75 || cg.predictedErrorTime!=0) failures++;
    } else if (x[0]!=136 || x[1]!=7 || x[2]!=28 || own.yawError!=28 ||
               cg.predictedErrorTime!=1000) failures++;
    if (ring[2].time != (fresh ? 0 : 10)) failures++;
}
int main(void) {
    int m,s,t,h;
    for(m=0;m<4;m++) for(s=0;s<2;s++) for(t=0;t<2;t++) for(h=0;h<3;h++)
        example(m,s,t,h);
    printf("%d failures in 48 prediction scenarios\n",failures);
    return failures!=0;
}
""")


if __name__ == "__main__":
    main()
