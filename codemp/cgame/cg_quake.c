/* GPL-2.0. Presentation for locally built MapForge archives. */
#include "cg_local.h"
#include "../game/bg_quake.h"
#include <stdio.h>
#include <stdlib.h>
#include <math.h>

#define Q1_INLINE 1024
typedef struct { int key,frame,old,changed; } pose_t;
typedef struct { vec3_t pos; int kind,until; } flash_t;
static struct {
    int active,mode,rules,seats,epoch,ack,lastTrack,messageUntil,finale,next;
    q1_bank_t bank;
    char prompt[64],text[512];
    qhandle_t models[Q1_MEDIA];
    sfxHandle_t sounds[Q1_SOUND_COUNT];
    pose_t poses[MAX_GENTITIES+1];
    flash_t lights[64];
} view;

int CGQ_Active(void) { return view.active; }
float BG_Q1PlayerScale(void) { return view.active && view.rules!=Q1_CLASSIC?view.bank.scale:0.f; }
float BG_Q1SwimScale(void) {
    return view.active && view.mode<Q1_DM && view.rules==Q1_JA?view.bank.scale:0.f;
}
int CGQ_SourceMovement(void) { return view.active && view.rules!=Q1_JA; }
int CGQ_Classic(void) { return view.active && view.rules==Q1_CLASSIC; }
void CGQ_Init(void) {
    char alias[48]={0},hash[65]={0};
    const char *info=CG_ConfigString(CS_QUAKE_LOCAL);
    memset(&view,0,sizeof view);
    if (!info || strncmp(info,"Q1V1 ",5)) return;
    if (sscanf(info,"Q1V1 %47s%64s%d%d%d%d",alias,hash,&view.mode,&view.rules,&view.seats,&view.epoch)!=6 ||
        !BG_Q1Manifest(&view.bank,alias,1) || strcmp(hash,view.bank.hash) ||
        view.seats<1 || view.seats>Q1_SEATS || view.rules<Q1_CLASSIC || view.rules>Q1_HYBRID) {
        trap->Error(ERR_DROP,"Q1 local data does not match %s. In MapForge select the same edition and rebuild the map and bank.",alias);
        return;
    }
    view.lastTrack=-1; view.active=1;
    trap->Print("Q1 local %s protocol 1 %s models=%d sounds=%d scale=%.3f\n",alias,
        view.bank.hash,view.bank.modelCount,view.bank.soundCount,view.bank.scale);
}
static sfxHandle_t sample(int n) {
    if (n<1 || n>view.bank.soundCount) return 0;
    if (!view.sounds[n]) {
        view.sounds[n]=trap->S_RegisterSound(va("sound/q1/%s/s%d.wav",view.bank.group,n));
    }
    return view.sounds[n];
}
void CGQ_Music(void) {
    int track=0,n;
    fileHandle_t f=0;
    char path[MAX_QPATH];
    if (!view.active || sscanf(CG_ConfigString(CS_MUSIC),"q1track %d",&track)!=1 ||
        track==view.lastTrack || track<0 || track>255) return;
    view.lastTrack=track;
    trap->S_StopBackgroundTrack();
    if (track<2) { trap->Print("Q1 music silent on this map\n"); return; }
    Com_sprintf(path,sizeof path,"music/q1/%s/track%02d.mp3",view.bank.group,track);
    n=trap->FS_Open(path,&f,FS_READ);
    if (f) trap->FS_Close(f);
    if (n<=0) { trap->Print("Q1 local track %02d missing for %s. Continuing silently.\n",track,view.bank.group); return; }
    trap->S_StartBackgroundTrack(path,path,qfalse);
    trap->Print("Q1 local music %s track %02d loop\n",view.bank.group,track);
}
void CGQ_Ack(void) {
    int i;
    if (!view.active || !cg.snap) return;
    if (!view.ack) {
        trap->SendClientCommand(va("q1ack %s %s %d",view.bank.alias,view.bank.hash,view.epoch));
        view.ack=1;
        trap->Print("Q1 acknowledged %s epoch=%d\n",view.bank.alias,view.epoch);
    }
    for (i=0;i<ARRAY_LEN(view.lights);i++) {
        flash_t *l=&view.lights[i];
        if (l->until>cg.time) trap->R_AddLightToScene(l->pos,(float)(l->until-cg.time),1,.58f,.25f);
    }
}
int CGQ_Command(const char *cmd) {
    int n;
    if (!view.active) return 0;
    if (!strcmp(cmd,"q1text")) {
        n=atoi(CG_Argv(1));
        Q_strncpyz(view.text,CG_Argv(2),sizeof view.text);
        view.finale=n==Q1_FINALE;
        view.messageUntil=cg.time+(view.finale?60000:3500);
        trap->Print("Q1 %s\n",view.text);
        return 1;
    }
    if (!strcmp(cmd,"q1exit")) {
        Q_strncpyz(view.prompt,CG_Argv(1),sizeof view.prompt);
        return 1;
    }
    if (!strcmp(cmd,"q1fx")) {
        vec3_t org;
        int i,id,kind;
        n=atoi(CG_Argv(1));
        for (i=0;i<3;i++) org[i]=atoi(CG_Argv(2+i))*view.bank.scale;
        id=atoi(CG_Argv(5));
        kind=atoi(CG_Argv(9));
        if (kind==Q1_SOUND) {
            sfxHandle_t s=sample(n);
            if (s) {
                if (!atoi(CG_Argv(8))) trap->S_StartLocalSound(s,CHAN_AUTO);
                else trap->S_StartSound(org,(id>0 && id<ENTITYNUM_WORLD)?id:ENTITYNUM_WORLD,CHAN_AUTO,s);
            }
        } else if (kind==Q1_PARTICLE) {
            flash_t *l=&view.lights[view.next++%ARRAY_LEN(view.lights)];
            VectorCopy(org,l->pos); l->kind=-1-n;
            l->until=cg.time+(l->kind==3 || l->kind==4?280:75);
        }
        return 1;
    }
    return 0;
}
static void drawModel(int number,int key,int model,int frame,int skin,const vec3_t origin,
                      const vec3_t angles,int weapon) {
    refEntity_t r;
    pose_t *pose;
    vec3_t a;
    int i;
    float scale=view.bank.scale;
    if (number<0 || number>MAX_GENTITIES) return;
    pose=&view.poses[number];
    memset(&r,0,sizeof r);
    VectorCopy(origin,r.origin);
    VectorCopy(origin,r.oldorigin);
    VectorCopy(origin,r.lightingOrigin);
    VectorCopy(angles,a);
    r.reType=RT_MODEL;
    if (model>=Q1_INLINE) {
        int inlineID=model-Q1_INLINE;
        if (inlineID<=0 || inlineID>=cgs.numInlineModels || inlineID>=MAX_INLINE_MODELS) return;
        r.hModel=cgs.inlineDrawModel[inlineID];
        AnglesToAxis(a,r.axis);
    } else {
        const q1_media_t *m;
        if (model<1 || model>view.bank.modelCount) return;
        m=&view.bank.models[model];
        if (!view.models[model]) view.models[model]=trap->R_RegisterModel(
            va("models/q1/%s/m%d.md3",view.bank.group,model));
        r.hModel=view.models[model];
        frame=BG_Q1AFrame(&view.bank,model,frame,0,cg.time);
        r.skinNum=m->kind>=2?frame:BG_Q1AFrame(&view.bank,model,skin,1,cg.time);
        if (m->kind>=2) {
            if (m->kind==2 || m->kind==3) {
                VectorClear(a); a[YAW]=cg.refdef.viewangles[YAW]+180;
            } else if (m->kind!=5) {
                VectorCopy(cg.refdef.viewangles,a); a[YAW]+=180; a[PITCH]*=-1;
            }
        } else if (m->kind==0 && !weapon) a[PITCH]*=-1;
        if (m->flags&8) a[YAW]=AngleNormalize360(cg.time*.1f);
        AnglesToAxis(a,r.axis);
        scale*=m->unit;
        if (scale!=1) {
            for (i=0;i<3;i++) VectorScale(r.axis[i],scale,r.axis[i]);
            r.nonNormalizedAxes=qtrue;
        }
        if (pose->key!=key || cg.time<pose->changed || cg.time-pose->changed>400) {
            pose->frame=pose->old=frame; pose->changed=cg.time; pose->key=key;
        } else if (pose->frame!=frame) {
            pose->old=pose->frame; pose->frame=frame; pose->changed=cg.time;
        }
        r.frame=pose->frame; r.oldframe=pose->old;
        r.backlerp=fmaxf(0,1.0f-(cg.time-pose->changed)*.01f);
        if (weapon) r.renderfx=RF_DEPTHHACK|RF_FIRST_PERSON;
        if (m->flags&(1|2|4|16|32|64|128)) {
            if (m->flags&1) trap->R_AddLightToScene(origin,175,1,.6f,.2f);
        }
    }
    if (r.hModel) trap->R_AddRefEntityToScene(&r);
}
int CGQ_Render(centity_t *cent) {
    entityState_t *s=&cent->currentState;
    if (!view.active) return 0;
    if (CGQ_Classic() && s->number<MAX_CLIENTS) return 1;
    if (s->generic1!=Q1_PRESENT || s->eType!=ET_GENERAL) return 0;
    if (s->time2<0) {
        sfxHandle_t snd=sample(s->time);
        if (snd) trap->S_AddLoopingSound(s->number,cent->lerpOrigin,vec3_origin,snd);
        return 1;
    }
    if (s->owner>0 && s->owner==cg.snap->ps.generic1 && !cg.renderingThirdPerson) return 1;
    if (s->time&14) trap->R_AddLightToScene(cent->lerpOrigin,s->time&4?300:180,1,.78f,.34f);
    drawModel(s->number,s->constantLight^(s->modelindex<<16),s->modelindex+(s->solid==SOLID_BMODEL?1024:0),s->frame,s->time2,
        cent->lerpOrigin,cent->lerpAngles,0);
    return 1;
}
void CGQ_Weapon(void) {
    playerState_t *ps=&cg.predictedPlayerState;
    int m=ps->stats[Q1_PS_WEAPON];
    if (!m || ps->stats[STAT_HEALTH]<=0 || ps->pm_type==PM_INTERMISSION ||
        ps->persistant[PERS_TEAM]==TEAM_SPECTATOR || cg.renderingThirdPerson) return;
    drawModel(MAX_GENTITIES,m,m,ps->stats[Q1_PS_FRAME],0,cg.refdef.vieworg,cg.refdef.viewangles,1);
}

static float q1Advance(float size) {
    return size*.65f*(4.f*cgs.glconfig.vidHeight)/(3.f*cgs.glconfig.vidWidth);
}
static void label(float x,float y,float size,const float *color,const char *s) {
    CG_DrawStringExt(x,y,s,color,qtrue,qtrue,q1Advance(size),size,0);
}
static void center(float y,float size,const float *color,const char *s) {
    float w=(float)strlen(s)*q1Advance(size);
    label(320-w*.5f,y,size,color,s);
}
static void paragraph(float y,const vec4_t color,const char *s) {
    char line[61];
    while (*s && y<404) {
        int n=(int)strlen(s);
        if (n>60) {
            n=60;
            while (n>30 && s[n]!=' ') n--;
        }
        memcpy(line,s,n); line[n]=0;
        center(y,12,color,line); y+=16;
        s+=n; while (*s==' ') s++;
    }
}
/* Keep normal multiplayer score, target and duel overlays for competitive
 * sessions. The campaign roster is keyed by seat, not client number. */
int CGQ_Campaign(void) { return view.active && view.mode<Q1_DM; }
static int seatFor(char c) {
    if (c>='A' && c<='Z') return c-'A';
    if (c>='a' && c<='f') return 26+c-'a';
    return -1;
}
float CGQ_Party(float y) {
    const vec4_t paper={.94f,.95f,.97f,1},ready={.53f,.94f,.78f,1};
    const vec4_t gold={.97f,.74f,.35f,1},danger={1,.39f,.28f,1},ink={.035f,.055f,.078f,.75f};
    char slots[MAX_CLIENTS+1]={0},crew[Q1_SEATS*4+1]={0};
    int i,slot,player,count=0,more=0,waiting=0,ok=0;
    int expanded=cg.showScores || cg.snap->ps.pm_type==PM_INTERMISSION;
    float w=q1Advance(11)*22,x=632-w,top=y+4;
    if (!CGQ_Campaign() || view.mode!=Q1_COOP) return y;
    if (sscanf(CG_ConfigString(CS_QUAKE_LOCAL),
        "Q1V1 %*47s%*64s%*d%*d%*d%*d%*d%*d%*d%*d%*d%*d%32s%128s",slots,crew)!=2 ||
        strlen(crew)!=4*strlen(slots)) return y;
    player=cg.snap->ps.clientNum;
    for (i=0;i<view.seats;i++) {
        const char *role,*name;
        char word[16];
        const float *tone;
        int hp;
        for (slot=0;slot<MAX_CLIENTS && slots[slot] && seatFor(slots[slot])!=i;slot++) {}
        if (slot>=MAX_CLIENTS || !slots[slot]) continue;
        role=crew+4*slot;
        if (*role=='P') waiting++;
        if (*role=='R') ok++;
        if (!expanded && slot==player) continue;
        if (!expanded && count>=4) { more++; continue; }
        if (count && !(count%8)) { x-=w+4; }
        hp=Com_Clampi(0,999,((int)role[1]-48)*100+((int)role[2]-48)*10+(int)role[3]-48);
        tone=hp<=25?danger:*role=='B'?gold:ready;
        name=cgs.clientinfo[slot].name;
        Q_strncpyz(word,*name?name:"Joining",sizeof word);
        Q_CleanStr(word);
        word[11]=0;
        y=top+20*(count%8);
        CG_FillRect(x,y,w,19,ink);
        CG_FillRect(x,y,1.5f,19,tone);
        label(x+4,y+2,11,paper,word);
        label(x+w-q1Advance(11)*9,y+2,11,tone,
            va("%s %3d",*role=='B'?"BOT":*role=='R'?" RD":slot==player?"YOU":"   ",hp));
        CG_FillRect(x+4,y+15,(w-8)*Com_Clampi(0,100,hp)*.01f,1.5f,tone);
        ++count;
    }
    if (more) label(x+4,y+21,10,paper,va("+%d   Tab for squad",more));
    if (*view.prompt) center(350,10,ready,va("%d of %d ready",ok,ok+waiting));
    return count?top+(count>8?8:count)*20+(more?15:0)+4:top;
}
void CGQ_Hud(void) {
    const vec4_t amber={1,.72f,.33f,1},light={.96f,.9f,.77f,1},red={1,.32f,.21f,1};
    const vec4_t panel={.075f,.05f,.04f,.78f};
    playerState_t *ps=&cg.snap->ps;
    unsigned items=(ps->stats[Q1_PS_ITEMS_LO]&65535)|((unsigned)ps->stats[Q1_PS_ITEMS_HI]<<16);
    int now=ps->stats[Q1_PS_SECONDS]&65535;
    if (cg.levelShot || (cg_draw2D.integer==0 && !cg.showScores)) return;
    if (CGQ_Classic() || cg.showScores || ps->pm_type==PM_INTERMISSION)
        CGQ_Party(cg.showScores || ps->pm_type==PM_INTERMISSION?94:6);
    if (view.rules!=Q1_CLASSIC) {
        int keys=0,kills=0,enemies=0,secrets=0,total=0,runes=0;
        char slots[33]={0},debug[16]={0};
        const char *info=CG_ConfigString(CS_QUAKE_LOCAL);
        sscanf(info,"Q1V1 %*47s%*64s%*d%*d%*d%*d%d%d%d%d%d%d%32s",
            &keys,&kills,&enemies,&secrets,&total,&runes,slots);
        if (ps->clientNum<0 || ps->clientNum>=32 || seatFor(slots[ps->clientNum])<0) {
            center(224,14,amber,"Waiting for a campaign seat");
            center(246,11,light,"The host can assign returning players from the Squad menu.");
            return;
        }
        trap->Cvar_VariableStringBuffer("cg_q1Debug",debug,sizeof debug);
        if (cg.showScores || atoi(debug) || ps->pm_type==PM_INTERMISSION) {
            CG_FillRect(135,45,370,38,panel);
            center(48,12,amber,va("%s   /   Kills %d of %d     Secrets %d of %d     Runes %d",
                view.bank.map,kills,enemies,secrets,total,runes));
            center(64,10,light,va("Seat %d   /   Saber style %d   /   Force %d   /   Track %d",
                seatFor(slots[ps->clientNum])+1,ps->fd.saberAnimLevel,ps->fd.forcePower,view.lastTrack));
        }
        if (keys&0x60000) center(398,12,amber,va("%s  %s",(keys&0x20000)?"Silver key":"",
            (keys&0x40000)?"Gold key":""));
        if (ps->pm_type==PM_INTERMISSION) center(410,13,light,"Press attack to continue");
        else if (ps->stats[STAT_HEALTH]<=0) center(285,13,red,"Press attack to respawn");
        if (view.messageUntil>cg.time) paragraph(view.finale?160:120,light,view.text);
        if (*view.prompt) {
            CG_FillRect(154,294,332,53,panel);
            center(298,14,amber,va("Exit to %s",view.prompt));
            center(316,11,light,"Esc   /   Quake party   /   Ready or cancel");
        }
        return;
    }
    if (!ps->generic1) {
        center(224,14,amber,"Waiting for a campaign seat");
        center(246,11,light,"Use quake_party to view members.");
        return;
    }
    if (ps->pm_type==PM_INTERMISSION) {
        center(88,19,amber,view.bank.map);
        center(122,15,light,va("Kills %d / %d     Secrets %d / %d     %d:%02d",
             ps->stats[Q1_PS_KILLS],ps->stats[Q1_PS_TOTAL],ps->stats[Q1_PS_SECRETS],
             ps->stats[Q1_PS_TOTAL_SECRETS],now/60,now%60));
        center(414,12,amber,"Press attack to continue");
    } else {
        CG_FillRect(176,433,288,36,panel);
        CG_FillRect(176,433,288,1,amber);
        center(438,10,amber,"ARMOR          HEALTH          AMMO");
        center(449,16,ps->stats[STAT_HEALTH]<=25?red:light,
            va("%3d       %3d       %3d",ps->stats[STAT_ARMOR],ps->stats[STAT_HEALTH],ps->stats[Q1_PS_AMMO]));
        if (ps->stats[STAT_HEALTH]<=0) center(283,14,red,"Press attack to respawn");
        else {
            CG_FillRect(319.5f,236,1,8,light);
            CG_FillRect(316,239.5f,8,1,light);
        }
        if (items&0x60000) center(415,12,amber,va("%s  %s",(items&0x20000)?"Silver key":"",
            (items&0x40000)?"Gold key":""));
        if (cg.showScores) center(56,12,light,va("%s   %d:%02d   Kills %d/%d   Secrets %d/%d   Runes %d",
             view.bank.map,now/60,now%60,ps->stats[Q1_PS_KILLS],ps->stats[Q1_PS_TOTAL],
             ps->stats[Q1_PS_SECRETS],ps->stats[Q1_PS_TOTAL_SECRETS],ps->stats[Q1_PS_FLAGS]));
    }
    if (view.messageUntil>cg.time) paragraph(view.finale?160:120,light,view.text);
    if (*view.prompt) {
        center(302,15,amber,va("Exit to %s",view.prompt));
        center(322,12,light,"quake_ready     quake_cancel");
    }
}
