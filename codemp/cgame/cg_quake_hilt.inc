/* GPL-2.0. Included by cg_players.c next to the native hilt code.
 * The controller can bind after an initial spectator snapshot, or replace a
 * companion in a live world. An existing G2 slot or a cached weapon enum
 * alone does not establish that the hand is carrying the requested model. */
#include "../game/bg_quake.h"
static void CGQ_CheckHilt(centity_t *cent,clientInfo_t *ci) {
    typedef struct {
        void *body,*hilt;
        int next,reported;
    } hiltCheck_t;
    static hiltCheck_t checks[MAX_CLIENTS];
    hiltCheck_t *check;
    int slot=cent->currentState.number;
    int present,changed;
    void *hilt;
    char actual[MAX_QPATH*2]={0},wanted[MAX_QPATH*2]={0},debug[16]={0};
    const char *path;
    if (!CGQ_Active() || CGQ_Classic() || !cent->ghoul2 || !ci ||
        slot<0 || slot>=MAX_CLIENTS || cent->currentState.eType!=ET_PLAYER ||
        (cent->currentState.eFlags&EF_DEAD) || cent->torsoBolt ||
        cent->currentState.weapon!=WP_SABER || cent->currentState.saberInFlight) return;
    hilt=ci->saber[0].model[0]?ci->ghoul2Weapons[0]:NULL;
    path=ci->saber[0].model;
    if (!hilt || !trap->G2API_HasGhoul2ModelOnIndex(&hilt,0)) {
        hilt=CG_G2WeaponInstance(cent,WP_SABER);
        path="models/weapons2/saber/saber_w.glm";
    }
    if (!hilt || !trap->G2API_HasGhoul2ModelOnIndex(&hilt,0)) return;
    check=&checks[slot];
    present=trap->G2API_HasGhoul2ModelOnIndex(&cent->ghoul2,1);
    changed=check->body!=cent->ghoul2 || check->hilt!=hilt;
    if (present && !changed && cg.time<check->next && cg.time>=check->next-400) return;
    check->body=cent->ghoul2;
    check->hilt=hilt;
    check->next=cg.time+400;
    trap->G2API_GetSurfaceName(hilt,0,0,wanted);
    if (present) trap->G2API_GetSurfaceName(cent->ghoul2,0,1,actual);
    if (changed || !present || Q_stricmp(actual,wanted)) {
        // Copy the selected hilt, including the blade bolts and skin. Keep
        // the off-hand saber, holster and throw systems in charge of slot 2.
        trap->G2API_CopySpecificGhoul2Model(hilt,0,cent->ghoul2,1);
        cent->ghoul2weapon=hilt;
        cent->weapon=WP_SABER;
        if (trap->G2API_HasGhoul2ModelOnIndex(&cent->ghoul2,1))
            trap->G2API_GetSurfaceName(cent->ghoul2,0,1,actual);
        check->reported=0;
    }
    if (!check->reported) {
        trap->Cvar_VariableStringBuffer("cg_q1DebugHilt",debug,sizeof debug);
        if (atoi(debug)) trap->Print("Q1 hilt client=%d local=%d selected=%s model=%s expected=%s attached=%s\n",
            slot,slot==cg.clientNum,ci->saberName,path,wanted,actual);
        check->reported=1;
    }
}

