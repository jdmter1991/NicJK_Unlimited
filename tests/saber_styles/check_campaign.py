"""Exercise learned campaign styles through the single-hilt queue used in MP."""

from check_restore import GAME, HERE, compile_test, extract


def main():
    types = (HERE / "restore_test.c.in").read_text(encoding="utf-8").split("/* PRODUCTION */")[0]
    commands = GAME / "g_cmds.c"
    functions = [
        extract(GAME / "bg_saberLoad.c", "WP_SaberStyleValidForSaber"),
        extract(commands, "G_UsesSingleSaber"),
        extract(GAME / "g_campaign.c", "G_CampaignCycleStyle"),
    ]
    compile_test(types + r"""
#include <assert.h>
#include <string.h>
#define EF_ROTS_COMBAT (1 << 12)
typedef struct { struct { int number; } s; gclient_t *client; } gentity_t;
typedef struct { int known, style; } campaignSaber_t;
static campaignSaber_t learned;
static campaignSaber_t Campaign_Saber(int n) { (void)n; return learned; }
static struct { int integer; } developer;
#define Com_Printf printf

""" + "\n".join(functions) + r"""

static void load(gclient_t *cl, int style) {
    memset(cl, 0, sizeof(*cl));
    cl->saber[0].model[0] = 'a';
    cl->saber[0].numBlades = 1;
    cl->ps.fd.saberAnimLevel = cl->ps.fd.saberDrawAnimLevel = cl->ps.fd.saberAnimLevelBase = style;
    cl->sess.saberLevel = SS_TAVION;
    cl->ps.fd.forcePowerLevel[FP_SABER_OFFENSE] = 1;
}
static void check(const gclient_t *cl, int active, int pending) {
    assert(cl->ps.fd.saberAnimLevel == active);
    assert(cl->ps.fd.saberDrawAnimLevel == active);
    assert(cl->ps.fd.saberAnimLevelBase == active);
    assert(cl->sess.saberLevel == SS_TAVION);
    assert(cl->saberCycleQueue == pending);
}
int main(void) {
    int mask, forbidden, start, count = 0;
    gclient_t cl;
    gentity_t e = { {0}, &cl };
    for (mask = 1; mask < 8; ++mask) {
        for (forbidden = 0; forbidden < 8; ++forbidden) {
            for (start = SS_FAST; start <= SS_STRONG; ++start) {
                int i, expected = start;
                load(&cl, start);
                learned.known = mask << 1;
                learned.style = start;
                cl.saber[0].stylesForbidden = forbidden << 1;
                for (i = 1; i <= 3; ++i) {
                    int next = SS_FAST + (start - SS_FAST + i) % 3;
                    if ((mask & ~forbidden) & (1 << (next - 1))) {
                        expected = next;
                        break;
                    }
                }
                cl.ps.weaponTime = 500;
                assert(G_CampaignCycleStyle(&e, qfalse));
                check(&cl, start, expected == start ? SS_NONE : expected);
                cl.ps.weaponTime = 0;
                if (cl.saberCycleQueue) assert(G_CampaignCycleStyle(&e, qtrue));
                check(&cl, expected, SS_NONE);
                load(&cl, start);
                cl.saber[0].stylesForbidden = forbidden << 1;
                assert(G_CampaignCycleStyle(&e, qfalse));
                check(&cl, expected, SS_NONE);
                ++count;
            }
        }
    }

    learned.known = (1 << SS_MEDIUM) | (1 << SS_STRONG);
    learned.style = SS_MEDIUM;
    load(&cl, SS_MEDIUM);
    cl.ps.weaponTime = 240;
    assert(G_CampaignCycleStyle(&e, qfalse));
    check(&cl, SS_MEDIUM, SS_STRONG);
    assert(G_CampaignCycleStyle(&e, qfalse));
    check(&cl, SS_MEDIUM, SS_NONE);
    assert(G_CampaignCycleStyle(&e, qfalse));
    cl.saber[0].stylesForbidden = 1 << SS_STRONG;
    cl.ps.weaponTime = 0;
    assert(G_CampaignCycleStyle(&e, qtrue));
    check(&cl, SS_MEDIUM, SS_NONE);

    load(&cl, SS_MEDIUM);
    cl.ps.eFlags = EF_ROTS_COMBAT;
    assert(!G_CampaignCycleStyle(&e, qfalse));
    check(&cl, SS_MEDIUM, SS_NONE);
    cl.ps.eFlags = 0;
    cl.saber[1].model[0] = 'b';
    assert(!G_CampaignCycleStyle(&e, qfalse));
    cl.saber[1].model[0] = 0;
    cl.saber[0].saberFlags = SFL_TWO_HANDED;
    assert(!G_CampaignCycleStyle(&e, qfalse));
    cl.saber[0].saberFlags = 0;
    learned.known = 0;
    assert(!G_CampaignCycleStyle(&e, qfalse));
    check(&cl, SS_MEDIUM, SS_NONE);
    printf("Campaign saber cycling passed %d immediate and %d queued cases plus cancellation, hilt changes and isolation.\n", count, count);
    return 0;
}
""")


if __name__ == "__main__":
    main()
