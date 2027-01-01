/* GPL-2.0. NicJK multiplayer server adapter for locally installed Quake data.
 * The VM owns imported objects. A network slot only holds a revocable controller. */
#include "g_local.h"
#include "bg_quake.h"
#include "g_quake_ja.h"
#include "w_saber.h"
#include "../quake/native.h"
#include "../quake/store.h"
#include "../quake/nav.h"
#include <stdio.h>
#include <stdlib.h>
#include <math.h>

#define Q1_EDICTS 8192
#define Q1_INLINE 1024
#define Q1_DORMANT 0
#define Q1_WAIT 1
#define Q1_SYNC 2
#define Q1_PLAY 3

typedef struct {
    int seat, state, first, bot, deadline, ready, impulse, rebound, reset, lastInput, loading;
    int wasDead, lastHealth, useAfter, healAfter, healPulse, hurtUntil;
    int bankExitUntil;
    int gripRef,gripUntil,gripPulse;
    float gripZ;
} connection_t;
typedef struct {
    int ref, index, changed;
} replica_t;
typedef struct {
    vec3_t lip,dir,turn,bank;
    float height;
    int start,until,ready;
} jumpTrail_t;
typedef struct {
    int phase,started,stamp,trace,leader;
    int coverUntil,coverCheck,guardUntil;
    vec3_t cover;
    jumpTrail_t flight;
} jumpRun_t;
typedef struct {
    int active, pending, frozen, elapsed, moving, paused, lastUpdate, fillNext, startSaved;
    int lastBotSuffix;
    int tickCost, peak, stepCount, dropped, readyTimeout, lastHumans, err, lastMusic;
    int epoch, live, visible, effects, skipped, nextReport;
    q1_bank_t bank;
    q1_party_t party;
    q1_equipment_t gear;
    q1_state_t world;
    char home[MAX_OSPATH];
    char status[MAX_STRING_CHARS];
    connection_t slots[MAX_CLIENTS];
    replica_t proxies[Q1_EDICTS];
    int model[Q1_MODELS], owners[Q1_SEATS], intro[Q1_SEATS];
    q1_entity_t ed[Q1_EDICTS];
    q1_player_t player[Q1_SEATS];
    int orderUntil[Q1_SEATS], botUpdate[Q1_SEATS], chase[Q1_SEATS];
    int refillAfter[Q1_SEATS];
    int navTrace[Q1_SEATS];
    int bankUntil[Q1_SEATS];
    int surfacing[Q1_SEATS],checkAir[Q1_SEATS];
    vec3_t airGoal[Q1_SEATS];
    vec3_t bankPoint[Q1_SEATS];
    vec3_t lastFooting[Q1_SEATS];
    int footingUntil[Q1_SEATS];
    jumpTrail_t recording[Q1_SEATS],crossing[Q1_SEATS];
    jumpRun_t run[Q1_SEATS];
    int seenUntil[Q1_SEATS], patrolUntil[Q1_SEATS], patrolIndex[Q1_SEATS];
    int seenFlying[Q1_SEATS];
    vec3_t lastSeen[Q1_SEATS], patrolPoint[Q1_SEATS];
    q1_usercmd_t botInput[Q1_SEATS];
} bridge_t;
static bridge_t qs;
static q1_bank_t nextBank;
static void jaRecord(int travel);
static int clearShot(int seat,const vec3_t eye,const vec3_t to,int target);

static int setting(const char *name,int def,int min,int max) {
    char value[64];
    int x;
    trap->Cvar_VariableStringBuffer(name,value,sizeof value);
    x=*value?atoi(value):def;
    return x<min?min:x>max?max:x;
}
static void arg(int n,char *out,int size) {
    out[0]=0;
    if (n<trap->Argc()) trap->Argv(n,out,size);
}
static void clean(char *dest,const char *src,int size) {
    int n=0;
    if (src) for (;*src && n<size-1;src++) {
        unsigned char c=(unsigned char)*src;
        if (c=='\n' || c=='\r' || c=='\t') c=' ';
        if (c>126) c&=127;
        if (c>=32 && c!='"' && c!='\\' && c!=';' && c!='%' && c!='^') dest[n++]=c;
    }
    dest[n]=0;
}
static void say(int slot,const char *text) {
    char s[740];
    clean(s,text,sizeof s);
    if (slot<0) trap->Print("Q1 %s\n",s);
    else trap->SendServerCommand(slot,va("print \"^3Quake^7 %s\n\"",s));
}
static void tellAll(const char *text) {
    char s[740];
    clean(s,text,sizeof s);
    trap->Print("Q1 %s\n",s);
    trap->SendServerCommand(-1,va("print \"^3Quake^7 %s\n\"",s));
}
int GQ_Active(void) { return qs.active; }
float BG_Q1PlayerScale(void) { return GQ_Jedi()?qs.bank.scale:0.f; }
int GQ_Classic(void) { return qs.active && qs.party.game.rules==Q1_CLASSIC; }
static int cap(void) { return qs.party.game.capacity; }
static int campaign(void) { return qs.party.game.mode<Q1_DM; }
float BG_Q1SwimScale(void) {
    return qs.active && campaign() && qs.party.game.rules==Q1_JA?qs.bank.scale:0.f;
}
static int people(void) {
    int i,n=0;
    for (i=0;i<level.maxclients;i++) if (qs.slots[i].state==Q1_PLAY && !qs.slots[i].bot) ++n;
    return n;
}
static int onSeat(int seat) {
    return seat>=0 && seat<cap() && qs.party.members[seat].id!=0;
}
static int owner(int seat) {
    return seat>=0 && seat<cap()?qs.owners[seat]-1:-1;
}

static void readWorld(int full) {
    int i;
    if (!Q1_State(&qs.world)) return;
    if (full) {
        for (i=1;i<qs.world.entities;i++) {
            q1_entity_t *e=&qs.ed[i];
            if (!Q1_Entity(i,e)) e->ref=0;
        }
    }
    for (i=0;i<cap();i++) {
        if (!full && !Q1_Entity(i+1,&qs.ed[i+1])) qs.ed[i+1].ref=0;
        if (!Q1_Player(i,&qs.player[i])) qs.player[i].active=0;
        else if (qs.player[i].fixangle) {
            if (owner(i)>=0) qs.slots[owner(i)].reset=1;
            Q1_AckView(i);
        }
    }
}

static int checkpoint(const char *slot,int quiet) {
    if (!qs.active || !campaign() || qs.party.practice || qs.err || !BG_Q1Name(slot,33)) return 0;
    qs.party.game.skill=qs.world.skill;
    qs.party.game.flags=qs.world.flags;
    jaRecord(0);
    if (!Q1_SaveParty(qs.home,slot,&qs.party,&qs.gear)) {
        trap->Print("Q1 save failed %s\n",Q1_StorageError());
        return 0;
    }
    trap->Print("Q1 saved %s %s %.3f flags=%d keys=%d killed=%d secrets=%d\n",slot,qs.bank.alias,
        qs.world.time,qs.world.flags,qs.world.keys,qs.world.kills,qs.world.secrets);
    if (!quiet) trap->SendServerCommand(-1,va("print \"^3Quake^7 Saved %s\n\"",slot));
    return 1;
}
static int loadAssets(void) {
    void *p,*b,*e;
    q1_blob_t prog,map,ent;
    q1_brush_t extra[128];
    int ok=0,i,count=0;
    size_t bytes=0;
    for (i=1;i<=qs.bank.modelCount;i++) if (qs.bank.models[i].kind==1) {
        void *data;
        int length;
        if (count>=ARRAY_LEN(extra)) goto done;
        length=BG_Q1File(va("q1data/%s_%d.qbc",qs.bank.group,i),16<<20,&data);
        if (!length || (bytes+=length)>(128u<<20)) {
            free(data);
            trap->Print("Q1 rebuild bank %s for collision model %d\n",qs.bank.group,i);
            goto done;
        }
        extra[count].name=qs.bank.models[i].name;
        extra[count].bsp.bytes=data;
        extra[count++].bsp.length=length;
    }
    prog.length=BG_Q1File(va("q1data/%s.qvm6",qs.bank.group),16<<20,&p); prog.bytes=p;
    map.length=BG_Q1File(va("q1data/%s.bspq",qs.bank.alias),256<<20,&b); map.bytes=b;
    ent.length=BG_Q1File(va("q1data/%s.entq",qs.bank.alias),16<<20,&e); ent.bytes=e;
    ok=p && b && Q1_LoadProfile(&qs.party.game,prog,map,ent,extra,count);
    free(p); free(b); free(e);
done:
    for (i=0;i<count;i++) free((void *)extra[i].bsp.bytes);
    return ok;
}
static int media(int n) {
    int id;
    const char *path;
    if (n<=0 || n>=Q1_MODELS) return 0;
    if (!qs.model[n]) {
        path=Q1_Model(n);
        id=*path=='*'?Q1_INLINE+atoi(path+1):BG_Q1Model(&qs.bank,path);
        if (!id) trap->Print("Q1 missing local model %s\n",path);
        qs.model[n]=id?id:-1;
    }
    return qs.model[n]<0?0:qs.model[n];
}
static void light(int i,const char *name) {
    int j=0,k,maxval=12;
    char pattern[128];
    if (i<0 || i>=MAX_LIGHT_STYLES || !*name) return;
    if (i>0 && i<32) for (k=0;name[k];k++) if (name[k]-'a'>maxval) maxval=name[k]-'a';
    for (k=0;name[k] && j<126;k++) {
        int v=name[k]-'a';
        if (v<0 || v>25) return;
        v=(25*v+maxval/2)/maxval;
        pattern[j]=(char)('a'+(v>25?25:v)); pattern[j+1]=pattern[j]; j+=2;
    }
    pattern[j]=0;
    for (k=0;k<3;k++) trap->SetConfigstring(CS_LIGHT_STYLES+3*i+k,pattern);
}
static void music(void) {
    if (qs.world.track!=qs.lastMusic) {
        qs.lastMusic=qs.world.track;
        trap->SetConfigstring(CS_MUSIC,va("q1track %d",qs.world.track));
        trap->Print("Q1 track %s %d\n",qs.bank.group,qs.world.track);
    }
}
/* Classic companions own real server slots. Drain the reliable command stream
 * even though their decisions use the world directly, outside BotAI(). */
static void drainBots(void) {
    int i;
    char line[MAX_STRING_CHARS];
    for (i=0;i<level.maxclients;i++) {
        if (!qs.slots[i].bot || qs.slots[i].state<Q1_SYNC) continue;
        while (trap->BotGetServerCommand(i,line,sizeof line)) { }
    }
}
static void present(int slot,const char *command) {
    int i;
    for (i=0;i<level.maxclients;i++) {
        if (slot>=0 && i!=slot) continue;
        if (qs.slots[i].state==Q1_PLAY && !qs.slots[i].bot) trap->SendServerCommand(i,command);
    }
}
/* QuakeC often assembles one line with several sprint() calls, including a
 * final newline. Batch those fragments per audience, never across ticks. */
typedef struct { int kind; char text[512]; } q1_line_t;
static int ammoMessage(const char *text) {
    static const char *names[]={"shells","nails","rockets","cells","the shotgun","the super shotgun","the double-barrelled shotgun",
        "the nailgun","the super nailgun","the grenade launcher","the rocket launcher","the thunderbolt"};
    const char *p;
    int i;
    if (!Q_stricmpn(text,"You got ",8) || !Q_stricmpn(text,"You get ",8)) p=text+8;
    else if (!Q_stricmpn(text,"You receive ",12)) p=text+12;
    else return 0;
    if (!Q_stricmpn(p,"the ",4) && (!Q_stricmp(p+4,"shells") || !Q_stricmp(p+4,"spikes") ||
        !Q_stricmp(p+4,"nails") || !Q_stricmp(p+4,"rockets") || !Q_stricmp(p+4,"cells"))) return 1;
    while (*p==' ' || (*p>='0' && *p<='9')) ++p;
    for (i=0;i<ARRAY_LEN(names);i++) if (!Q_stricmp(p,names[i])) return 1;
    return 0;
}
static void flushLine(int slot,q1_line_t *line) {
    int len=(int)strlen(line->text);
    while (len && line->text[len-1]==' ') line->text[--len]=0;
    if (!len) return;
    if (line->kind==Q1_FINALE || !GQ_Jedi() || !ammoMessage(line->text)) {
        if (setting("g_quakeDebug",0,0,2)) trap->Print("Q1 message slot=%d %s\n",slot,line->text);
        present(slot,va("q1text %d \"%s\"",line->kind,line->text));
    }
    line->text[0]=0;
}
static void events(int staging) {
    q1_event_t ev;
    int i,count=0;
    q1_line_t lines[MAX_CLIENTS+1]={0};
    while (Q1_Event(&ev)) {
        char s[512];
        int sound,slot=owner(ev.seat);
        if (ev.kind==Q1_LIGHT) { light(ev.value,ev.text); continue; }
        if (ev.kind==Q1_LOG) {
            if (setting("g_quakeDebug",0,0,1)) trap->Print("Q1 VM %s\n",ev.text);
            continue;
        }
        if (ev.kind==Q1_AMBIENT) {
            /* Ambient events are rebuilt from map spawn on every map load. */
            sound=BG_Q1Sound(&qs.bank,ev.text);
            if (sound && qs.effects<128) {
                gentity_t *a=G_Spawn(qtrue);
                vec3_t pos;
                VectorScale(ev.origin,qs.bank.scale,pos);
                a->classname="q1_ambient";
                a->s.eType=ET_GENERAL; a->s.generic1=Q1_PRESENT; a->s.time=sound;
                a->s.time2=-1; G_SetOrigin(a,pos);
                trap->LinkEntity((sharedEntity_t *)a);
                ++qs.effects;
            }
            continue;
        }
        if (staging || qs.moving) continue;
        if (ev.seat>=0 && slot<0 && ev.kind!=Q1_EXIT && ev.kind!=Q1_CHANGE) continue;
        switch(ev.kind) {
        case Q1_SOUND:
        case Q1_PARTICLE:
            sound=ev.kind==Q1_SOUND?BG_Q1Sound(&qs.bank,ev.text):-1-ev.value;
            if (ev.kind==Q1_SOUND && !sound) break;
            if (++count>32) { ++qs.skipped; break; }
            present(slot,va("q1fx %d %d %d %d %d %d %d %d %d",sound,
                (int)ev.origin[0],(int)ev.origin[1],(int)ev.origin[2],ev.entity&8191,ev.channel,
                (int)(ev.volume*255), (int)(ev.attenuation*64),ev.kind));
            break;
        case Q1_PRINT: case Q1_CENTER: case Q1_FINALE: {
            q1_line_t *line=&lines[slot+1];
            clean(s,ev.text,sizeof s);
            if (line->kind!=ev.kind || strlen(line->text)+strlen(s)>=sizeof line->text)
                flushLine(slot,line);
            line->kind=ev.kind;
            Q_strcat(line->text,sizeof line->text,s);
            if (ev.kind!=Q1_PRINT || strchr(ev.text,'\n')) flushLine(slot,line);
            break;
        }
        case Q1_EXIT:
            clean(s,ev.text,sizeof s);
            tellAll(va("Exit to %s. Use quake_ready or quake_cancel.",s));
            trap->SendServerCommand(-1,va("q1exit \"%s\"",s));
            break;
        case Q1_INTERMISSION:
            trap->Print("Q1 intermission\n");
            break;
        case Q1_CHANGE: trap->Print("Q1 travel request %s\n",ev.text); break;
        default: break;
        }
    }
    for (i=-1;i<level.maxclients;i++) flushLine(i,&lines[i+1]);
}

static void setRelay(const char *slot,int carryOwners) {
    char link[MAX_STRING_CHARS]={0};
    int i;
    if (carryOwners) for (i=0;i<level.maxclients;i++) {
        connection_t *c=&qs.slots[i];
        if (c->state==Q1_PLAY && onSeat(c->seat))
            Q_strcat(link,sizeof link,va("%d=%d ",i,qs.party.members[c->seat].id));
    }
    trap->Cvar_Set("g_q1Bindings",link);
    trap->Cvar_Set("g_q1Load",slot);
}
static int prepare(const char *slot,int mode,q1_party_t *saved) {
    if (!BG_Q1Name(slot,33) || !Q1_ReadSlot(qs.home,slot,mode,saved,0)) {
        trap->Print("Q1 cannot open checkpoint %s\n",Q1_StorageError()); return 0;
    }
    if (!BG_Q1Manifest(&nextBank,saved->alias,1) || strcmp(nextBank.campaign,saved->campaign) ||
        strcmp(nextBank.hash,saved->game.manifest)) {
        trap->Print("Q1 incompatible content. Rebuild %s and its bank with MapForge\n",saved->alias);
        return 0;
    }
    return 1;
}
static void queueMap(const char *alias,int mode,const char *slot,int keep) {
    if (!BG_Q1Name(alias,48) || qs.moving) return;
    qs.moving=1;
    setRelay(slot,keep);
    trap->Cvar_Set("g_quakeSession",mode==Q1_SOLO?"solo":mode==Q1_COOP?"coop":mode==Q1_TDM?"tdm":"dm");
    trap->SendConsoleCommand(EXEC_APPEND,va("map %s\n",alias));
}
static void transition(void) {
    int i;
    char alias[48],prefix[48];
    q1_party_t to=qs.party;
    int n=(int)strlen(qs.bank.alias)-(int)strlen(qs.bank.map);
    if (qs.moving || qs.err || !campaign()) return;
    if (n<4 || !BG_Q1Name(qs.world.destination,sizeof(qs.world.destination))) {
        tellAll("Invalid destination. Use the transition save."); qs.err=1; return;
    }
    Q_strncpyz(prefix,qs.bank.alias,n+1);
    Com_sprintf(alias,sizeof alias,"%s%s",prefix,qs.world.destination);
    Q_strlwr(alias);
    if (!BG_Q1Manifest(&nextBank,alias,0) || strcmp(qs.bank.campaign,nextBank.campaign)) {
        tellAll(va("Missing destination %s. Build its private map pack and resume the transition save.",alias));
        qs.err=1;
        return;
    }
    if (qs.party.practice) {
        trap->Cvar_Set("g_quakePractice","1");
        queueMap(alias,qs.party.game.mode,"",0); return;
    }
    to.sequence++;
    to.transition=1;
    to.game.flags=qs.world.flags;
    to.game.skill=qs.world.skill;
    Q_strncpyz(to.alias,alias,sizeof to.alias);
    Q_strncpyz(to.game.map,nextBank.map,sizeof to.game.map);
    Q_strncpyz(to.game.manifest,nextBank.hash,sizeof to.game.manifest);
    for (i=0;i<cap();i++) if (onSeat(i)) {
        q1_member_t *m=&to.members[i];
        m->target=0; m->order=0;
        if (!Q1_Carry(i,&m->carry)) {
            tellAll("Could not preserve a player's level parameters. Use the transition save.");
            qs.err=1; return;
        }
    }
    jaRecord(1);
    if (!Q1_SaveParty(qs.home,"relay",&to,&qs.gear)) {
        trap->Print("Q1 relay failed %s\n",Q1_StorageError());
        qs.err=1; return;
    }
    tellAll(va("Travel to %s. %d/%d kills, %d/%d secrets.",alias,qs.world.kills,
        qs.world.monsters,qs.world.secrets,qs.world.totalSecrets));
    queueMap(alias,to.game.mode,"relay",1);
}
static void bindings(void) {
    char list[MAX_STRING_CHARS];
    char *p;
    trap->Cvar_VariableStringBuffer("g_q1Bindings",list,sizeof list);
    trap->Cvar_Set("g_q1Bindings","");
    p=list;
    while (*p) {
        int i,s,id;
        if (sscanf(p,"%d=%d",&s,&id)!=2) break;
        if (s>=0 && s<level.maxclients && id>0) for (i=0;i<cap();i++)
            if (qs.party.members[i].id==id) qs.slots[s].rebound=i+1;
        p=strchr(p,' ');
        if (!p) break;
        p++;
    }
}
static void intro(void) {
    int i;
    for (i=0;i<cap();i++) if (onSeat(i) && !qs.player[i].active) {
        q1_member_t *m=&qs.party.members[i];
        if (Q1_Join(i,m->label,m->companion,&m->carry)) qs.intro[i]=1;
    }
}

static int jaProtect(int seat,int damage);
void GQ_Init(const char *map) {
    char mode[32],profile[32],load[40];
    q1_config_t *c=&qs.party.game;
    int i,restore=0;
    memset(&qs,0,sizeof qs);
    trap->Cvar_VariableStringBuffer("fs_homepath",qs.home,sizeof qs.home);
    trap->Cvar_VariableStringBuffer("g_quakeSession",mode,sizeof mode);
    trap->Cvar_VariableStringBuffer("g_quakeRules",profile,sizeof profile);
    trap->Cvar_VariableStringBuffer("g_q1Load",load,sizeof load);
    trap->Cvar_Set("g_q1Load","");
    trap->Cvar_Register(NULL,"q1protocol","",CVAR_SERVERINFO|CVAR_ROM);
    trap->Cvar_Set("q1protocol","");
    // Only an explicit Quake session on a converted map opts in.
    if (Q_stricmpn(map,"q1_",3) ||
        (Q_stricmp(mode,"solo") && Q_stricmp(mode,"coop") &&
         Q_stricmp(mode,"dm") && Q_stricmp(mode,"tdm"))) return;
    if (!BG_Q1Manifest(&qs.bank,map,1) || !qs.bank.logic) {
        trap->Error(ERR_DROP,"Q1 content missing for %s. Build this map and its matching game bank in MapForge.",map);
        return;
    }
    c->mode=!Q_stricmp(mode,"solo")?Q1_SOLO:!Q_stricmp(mode,"dm")?Q1_DM:
            !Q_stricmp(mode,"tdm")?Q1_TDM:Q1_COOP;
    c->rules=!*profile || !Q_stricmp(profile,"ja")?Q1_JA:!Q_stricmp(profile,"hybrid")?Q1_HYBRID:
             !Q_stricmp(profile,"classic")?Q1_CLASSIC:-1;
    c->capacity=c->mode==Q1_SOLO?1:setting("g_quakeSeats",4,1,Q1_SEATS);
    c->skill=setting("g_quakeSkill",1,0,3);
    c->confirmExit=setting("g_quakeConfirm",1,0,1);
    c->friendlyFire=setting("g_quakeFriendlyFire",0,0,1);
    c->blocking=setting("g_quakeBlocking",0,0,1);
    c->seed=0x5ca1ab1e;
    Q_strncpyz(c->map,qs.bank.map,sizeof c->map);
    Q_strncpyz(c->profile,qs.bank.group,sizeof c->profile);
    Q_strncpyz(c->manifest,qs.bank.hash,sizeof c->manifest);
    Q_strncpyz(qs.party.alias,map,sizeof qs.party.alias);
    Q_strncpyz(qs.party.campaign,qs.bank.campaign,sizeof qs.party.campaign);
    qs.party.practice=setting("g_quakePractice",0,0,1);
    if (*load) {
        if (!prepare(load,c->mode,&qs.party) || Q_stricmp(map,qs.party.alias)) {
            trap->Error(ERR_DROP,"Q1 checkpoint does not match %s",map); return;
        }
        restore=!qs.party.transition;
        bindings();
    }
    if (c->rules<Q1_CLASSIC || c->rules>Q1_HYBRID) {
        trap->Error(ERR_DROP,"Select ja, hybrid (saber with Quake movement) or classic."); return;
    }
    if (!loadAssets()) {
        trap->Error(ERR_DROP,"Q1 %s cannot initialize. %s",map,Q1_Error()); return;
    }
    qs.active=1;
    {
        q1_blob_t graph;
        void *data;
        q1_nav_stats_t nav;
        graph.length=BG_Q1File(va("q1data/%s.qng",map),192<<20,&data);
        graph.bytes=data;
        if (Q1_NavLoad(graph) && Q1_NavStats(&nav))
            trap->Print("Q1 paths %d nodes %d directed links\n",nav.nodes,nav.edges);
        else trap->Print("Q1 missing or stale navigation. Regenerate %s in MapForge.\n",map);
        free(data);
    }
    qs.lastMusic=-1;
    events(1);
    if (*load && !Q1_ReadParty(qs.home,load,c->mode,&qs.party,restore,&qs.gear)) {
        trap->Error(ERR_DROP,"Q1 %s cannot resume. %s",map,Q1_StorageError()); return;
    }
    if (qs.party.transition) {
        qs.party.transition=0; intro();
    }
    readWorld(1);
    if (qs.world.missing) {
        trap->Error(ERR_DROP,"Q1 %s has %d unresolved entity handlers",map,qs.world.missing); return;
    }
    for (i=0;i<MAX_LIGHT_STYLES;i++) light(i,Q1_Light(i));
    music();
    qs.epoch=1+setting("g_q1Epoch",0,0,999999999)%999999999;
    trap->Cvar_Set("g_q1Epoch",va("%d",qs.epoch));
    trap->SetConfigstring(CS_QUAKE_LOCAL,va("Q1V1 %s %s %d %d %d %d",map,qs.bank.hash,
        c->mode,c->rules,c->capacity,qs.epoch));
    trap->Cvar_Set("q1protocol",va("1-%s-%d-%d-%d-%d",qs.bank.group,c->mode,c->rules,cap(),qs.party.sequence));
    trap->Print("Q1 %s %s mode=%d rules=%d skill=%d capacity=%d entities=%d track=%d time=%.3f flags=%d keys=%d sequence=%d\n",
        restore?"resume":"start",map,c->mode,c->rules,c->skill,c->capacity,qs.world.entities,
        qs.world.track,qs.world.time,qs.world.flags,qs.world.keys,qs.party.sequence);
    qs.startSaved=restore;
    if (campaign() && GQ_Jedi()) Q1_SetProtect(jaProtect);
    qs.readyTimeout=level.time+setting("g_quakeSyncTimeout",30,5,120)*1000;
}
void GQ_Shutdown(void) {
    if (!qs.active) return;
    if (!qs.moving && qs.startSaved && setting("g_quakeAutoSave",1,0,1)) checkpoint("continue",1);
    trap->Print("Q1 shutdown fixedSteps=%d peakMs=%d discardedMs=%d eventSkips=%d\n",
        qs.stepCount,qs.peak,qs.dropped,qs.skipped);
    Q1_Unload();
    memset(&qs,0,sizeof qs);
}

#include "g_quake_ja.inc"

static void standby(int slot) {
    gentity_t *ent=&g_entities[slot];
    gclient_t *cl=ent->client;
    ent->r.svFlags|=SVF_NOCLIENT;
    ent->r.contents=0;
    ent->inuse=qtrue; ent->health=100;
    cl->ps.stats[STAT_HEALTH]=100;
    cl->ps.stats[STAT_MAX_HEALTH]=100;
    cl->ps.clientNum=slot; cl->ps.pm_type=PM_FREEZE;
    cl->ps.generic1=0;
    cl->ps.stats[Q1_PS_WEAPON]=0;
    cl->ps.stats[Q1_PS_ITEMS_LO]=0;
    cl->ps.stats[Q1_PS_ITEMS_HI]=0;
    cl->ps.groundEntityNum=ENTITYNUM_NONE;
    cl->ps.weapon=WP_NONE;
    if (!GQ_Jedi()) cl->ps.saberEntityNum=ENTITYNUM_NONE;
    cl->ps.saberHolstered=2;
    cl->ps.viewheight=22;
    cl->sess.sessionTeam=TEAM_SPECTATOR;
    cl->ps.persistant[PERS_TEAM]=TEAM_SPECTATOR;
    cl->ps.commandTime=level.time;
    ent->s.eType=ET_INVISIBLE;
    trap->UnlinkEntity((sharedEntity_t *)ent);
}
static int bindSeat(int slot,int seat) {
    connection_t *c=&qs.slots[slot];
    q1_member_t *m=&qs.party.members[seat];
    gclient_t *client=g_entities[slot].client;
    char name[32];
    int old=owner(seat),isNew=!m->id;
    if (old>=0 && (!qs.slots[old].bot || c->bot || m->fixed)) return 0;
    if (c->state==Q1_PLAY) return 0;
    clean(name,client->pers.netname,sizeof name);
    if (!isNew && !qs.player[seat].active && !qs.intro[seat]) return 0;
    if (isNew) {
        if (!Q1_Join(seat,name,c->bot,NULL)) return 0;
        m->id=++qs.party.nextMember;
        m->companion=c->bot;
        m->fixed=c->bot && setting("g_quakeFixedBots",0,0,1);
        memset(&qs.gear.seat[seat],0,sizeof(q1_loadout_t));
    } else {
        if (old>=0) jaCapture(seat,0);
        if (!Q1_Control(seat,name,c->bot)) return 0;
    }
    if (!c->bot || m->companion) Q_strncpyz(m->label,name,sizeof m->label);
    if (!c->bot) { m->companion=0; m->order=0; m->target=0; }
    qs.owners[seat]=slot+1;
    Q1_NavRelease(seat); qs.chase[seat]=0;
    qs.seenUntil[seat]=qs.patrolUntil[seat]=qs.patrolIndex[seat]=0;
    c->seat=seat; c->state=Q1_PLAY; c->reset=1; c->rebound=0; c->ready=0;
    c->lastInput=level.time;
    client->sess.sessionTeam=TEAM_FREE; client->ps.persistant[PERS_TEAM]=TEAM_FREE;
    client->ps.pm_type=PM_NORMAL; client->ps.eFlags^=EF_TELEPORT_BIT;
    qs.botUpdate[seat]=0;
    if (old>=0) {
        qs.slots[old].state=Q1_DORMANT;
        qs.slots[old].seat=-1;
        trap->DropClient(old,"Companion handed control to a player");
    }
    readWorld(0);
    if (GQ_Jedi()) jaSpawn(slot);
    if (!c->bot && qs.world.pending==1 && BG_Q1Name(qs.world.destination,sizeof qs.world.destination))
        trap->SendServerCommand(slot,va("q1exit \"%s\"",qs.world.destination));
    trap->Print("Q1 control slot=%d seat=%d member=%d bot=%d new=%d previous=%d hp=%.0f items=%d ammo=%.0f\n",
        slot,seat,m->id,c->bot,isNew,old,qs.player[seat].health,qs.player[seat].items,qs.player[seat].currentAmmo);
    return 1;
}
static void admit(int slot) {
    connection_t *c=&qs.slots[slot];
    int i,humans=people(),fixed=setting("g_quakeReserve",0,0,cap());
    if (c->state!=Q1_SYNC || qs.moving) return;
    if (c->rebound && !c->first && onSeat(c->rebound-1)) {
        if (bindSeat(slot,c->rebound-1)) return;
    }
    if (qs.world.pending) return;
    if (c->bot) {
        for (i=0;i<cap();i++) if (onSeat(i) && owner(i)<0 &&
            (qs.party.members[i].companion || setting("g_quakeTakeover",1,0,1)) &&
            !qs.slots[slot].rebound && (qs.party.members[i].companion || level.time>qs.readyTimeout) &&
            bindSeat(slot,i)) return;
    } else if (qs.party.game.mode==Q1_SOLO && onSeat(0)) {
        if (g_entities[slot].client->pers.localClient && bindSeat(slot,0)) return;
    }
    if (!c->bot && setting("g_quakeJoin",1,0,1)==0 && qs.startSaved) return;
    for (i=0;i<cap();i++) {
        if (onSeat(i)) continue;
        if (c->bot && i<fixed && humans<fixed) continue;
        if (bindSeat(slot,i)) return;
    }
    if (!c->bot) for (i=0;i<cap();i++) {
        q1_member_t *m=&qs.party.members[i];
        if (m->id && m->companion && !m->fixed && bindSeat(slot,i)) return;
    }
}
void GQ_ClientConnect(int slot,int firstTime) {
    connection_t *c;
    int rebound;
    if (!qs.active || slot<0 || slot>=level.maxclients) return;
    c=&qs.slots[slot];
    rebound=firstTime?0:c->rebound;
    memset(c,0,sizeof *c);
    c->first=firstTime; c->seat=-1; c->rebound=rebound; c->loading=1;
    c->deadline=level.time+setting("g_quakeSyncTimeout",30,5,120)*1000;
}
void GQ_Begin(int slot) {
    connection_t *c;
    if (!qs.active || slot<0 || slot>=level.maxclients) return;
    c=&qs.slots[slot];
    if (c->state==Q1_PLAY) { c->reset=1; return; }
    standby(slot);
    c->loading=0;
    c->bot=(g_entities[slot].r.svFlags&SVF_BOT)!=0;
    c->state=c->bot?Q1_SYNC:Q1_WAIT;
    if (!c->bot && qs.startSaved && !c->rebound && g_entities[slot].client->pers.localClient) {
        int wanted=setting("g_q1HostMember",0,0,999999999),i;
        trap->Cvar_Set("g_q1HostMember","0");
        for (i=0;i<cap();i++) if (wanted && qs.party.members[i].id==wanted && !qs.party.members[i].companion) {
            c->rebound=i+1; c->first=0;
        }
    }
    c->deadline=level.time+setting("g_quakeSyncTimeout",30,5,120)*1000;
    trap->GetUsercmd(slot,&g_entities[slot].client->pers.cmd);
    if (c->bot) admit(slot);
    trap->Print("Q1 begin slot=%d bot=%d bound=%d state=%d\n",slot,c->bot,c->rebound,c->state);
}
void GQ_Disconnect(int slot) {
    connection_t *c;
    if (!qs.active || slot<0 || slot>=level.maxclients) return;
    c=&qs.slots[slot];
    if (c->state==Q1_PLAY && owner(c->seat)==slot) {
        int seat=c->seat;
        if (GQ_Jedi()) {
            jaCapture(seat,0);
            Q1_Pose(seat,NULL);
        }
        Q1_NavRelease(seat); qs.chase[seat]=0;
        qs.seenUntil[seat]=qs.patrolUntil[seat]=qs.patrolIndex[seat]=0;
        qs.owners[seat]=0;
        if (!campaign() || (c->bot && qs.party.members[seat].companion && !qs.moving)) {
            Q1_Leave(seat);
            memset(&qs.gear.seat[seat],0,sizeof(q1_loadout_t));
            memset(&qs.party.members[seat],0,sizeof(q1_member_t));
        } else {
            q1_usercmd_t zero;
            memset(&zero,0,sizeof zero);
            VectorCopy(qs.player[seat].angles,zero.angles);
            Q1_Input(seat,&zero);
            Q1_Control(seat,qs.party.members[seat].label,1);
        }
        trap->Print("Q1 disconnected slot=%d seat=%d retained=%d\n",slot,seat,onSeat(seat));
    }
    memset(c,0,sizeof *c);
    c->seat=-1;
}
static void fill(void) {
    int i,n=0,waiting=0,available=0,count=level.bots.num;
    int target=setting("g_quakeFill",0,0,cap());
    int reserve=setting("g_quakeReserve",0,0,cap());
    if (!target || level.time<qs.fillNext || qs.world.pending || (!people() && !setting("g_quakeBotTest",0,0,1))) return;
    for (i=0;i<level.maxclients;i++) {
        if (qs.slots[i].state==Q1_PLAY) n++;
        else if (qs.slots[i].loading || qs.slots[i].state==Q1_WAIT ||
                 (qs.slots[i].state==Q1_SYNC && qs.slots[i].bot)) waiting++;
    }
    if (n+waiting>=target) return;
    for (i=0;i<cap();i++) {
        if (owner(i)>=0) continue;
        if (onSeat(i)) {
            if (qs.party.members[i].companion || (setting("g_quakeTakeover",1,0,1) && level.time>qs.readyTimeout))
                available++;
        } else if (i>=reserve || people()>=reserve) available++;
    }
    if (available<=waiting || n+waiting>=level.maxclients) return;
    qs.fillNext=level.time+800;
    /* Never assume a particular bot identity is present in the installed roster.
     * Console arguments are restricted to simple names supplied by G_InitBots. */
    for (i=0;i<count;i++) {
        const char *info=G_GetBotInfoByNumber((i+n+waiting)%count);
        const char *name=info?Info_ValueForKey(info,"name"):NULL;
        if (BG_Q1Name(name,64)) {
            int suffix=n+waiting+1;
            char label[32];
            // A second companion may start loading before the first has
            // claimed a seat. Also cover gaps left by a departing player.
            for (;;) {
                int j;
                if (suffix==qs.lastBotSuffix) suffix++;
                Com_sprintf(label,sizeof label,"Ranger%d",suffix++);
                for (j=0;j<level.maxclients;j++) {
                    char current[MAX_NETNAME];
                    if (level.clients[j].pers.connected==CON_DISCONNECTED) continue;
                    Q_strncpyz(current,level.clients[j].pers.netname,sizeof current);
                    Q_CleanStr(current);
                    if (!Q_stricmp(label,current)) break;
                }
                if (j==level.maxclients) break;
            }
            qs.lastBotSuffix=suffix-1;
            trap->SendConsoleCommand(EXEC_APPEND,va("addbot %s 3 free 0 %s\n",name,label));
            return;
        }
    }
    qs.fillNext=level.time+30000;
    trap->Print("Q1 no usable bot definitions. Check bot_enable and the local botfiles roster.\n");
}

static void feedback(int slot,int seat) {
    gentity_t *ent=&g_entities[slot];
    gclient_t *cl=ent->client;
    playerState_t *ps=&cl->ps;
    connection_t *c=&qs.slots[slot];
    q1_player_t *p=&qs.player[seat];
    q1_entity_t *e=&qs.ed[seat+1];
    if (!p->active || !e->ref) return;
    if (c->reset) {
        SetClientViewAngle(ent,p->angles);
        c->reset=0;
    }
    VectorScale(e->origin,qs.bank.scale,ps->origin);
    VectorScale(e->velocity,qs.bank.scale,ps->velocity);
    VectorCopy(ps->origin,ent->r.currentOrigin);
    VectorCopy(p->angles,ps->viewangles);
    ps->viewheight=(int)(p->view[2]*qs.bank.scale);
    ps->commandTime=cl->pers.cmd.serverTime;
    ps->speed=320; ps->gravity=800;
    ps->pm_type=qs.world.intermission?PM_INTERMISSION:PM_NORMAL;
    ps->groundEntityNum=(e->flags&512)?ENTITYNUM_WORLD:ENTITYNUM_NONE;
    ps->clientNum=slot; ps->generic1=seat+1;
    ps->stats[STAT_HEALTH]=ent->health=(int)p->health;
    ps->stats[STAT_ARMOR]=(int)p->armor;
    ps->stats[Q1_PS_WEAPON]=media(p->weaponModel);
    ps->stats[Q1_PS_FRAME]=p->weaponFrame;
    ps->stats[Q1_PS_ITEMS_LO]=p->items&65535;
    ps->stats[Q1_PS_ITEMS_HI]=(p->items>>16)&65535;
    ps->stats[Q1_PS_AMMO]=(int)p->currentAmmo;
    ps->stats[Q1_PS_KILLS]=qs.world.kills;
    ps->stats[Q1_PS_TOTAL]=qs.world.monsters;
    ps->stats[Q1_PS_SECRETS]=qs.world.secrets;
    ps->stats[Q1_PS_TOTAL_SECRETS]=qs.world.totalSecrets;
    ps->stats[Q1_PS_SECONDS]=(int)qs.world.time;
    ps->stats[Q1_PS_FLAGS]=qs.world.flags;
    ps->persistant[PERS_SCORE]=(int)p->frags;
    ps->persistant[PERS_TEAM]=TEAM_FREE;
    ps->weapon=WP_NONE;
    ps->saberHolstered=2;
    ent->s.eType=ET_INVISIBLE;
}
static void proxies(void) {
    int i;
    qs.visible=0;
    for (i=1;i<qs.world.entities || i<qs.live;i++) {
        q1_entity_t *e=&qs.ed[i];
        replica_t *p=&qs.proxies[i];
        int model=i<qs.world.entities && e->ref?media(e->model):0;
        // QuakeC clears the model of shootable triggers. Their bounds
        // still receive damage and gate progression. Keep the ordinary
        // proxy and damage path without assigning any render asset.
        int shootable=GQ_Jedi() && i>cap() && i<qs.world.entities && e->ref &&
            !e->model && e->solid==2 && e->damageable && e->health>0 &&
            e->classname && (!strcmp(e->classname,"trigger_once") ||
                             !strcmp(e->classname,"trigger_multiple"));
        gentity_t *a=p->index?&g_entities[p->index]:NULL;
        if (GQ_Jedi() && i<=cap() && owner(i-1)>=0) model=0;
        if (a && (a->s.generic1!=Q1_PRESENT || !a->inuse)) { a=NULL; p->index=0; }
        if (!model && !shootable) {
            if (a) { G_FreeEntity(a); p->index=0; }
            continue;
        }
        if (!a) {
            if (qs.visible>=ENTITYNUM_MAX_NORMAL-MAX_CLIENTS-64) { ++qs.skipped; continue; }
            a=G_Spawn(qfalse);
            if (!a || a-g_entities>=ENTITYNUM_MAX_NORMAL) {
                if (a) G_FreeEntity(a);
                ++qs.skipped; continue;
            }
            p->index=(int)(a-g_entities);
            a->classname="q1_proxy";
            a->s.generic1=Q1_PRESENT; a->s.eType=ET_GENERAL;
            a->s.pos.trType=TR_INTERPOLATE; a->s.apos.trType=TR_INTERPOLATE;
        }
        ++qs.visible;
        if (p->ref!=e->ref || p->changed!=model) {
            a->s.eFlags^=EF_TELEPORT_BIT;
            p->ref=e->ref;
            p->changed=model;
        }
        a->s.modelindex=model; a->s.frame=e->frame;
        a->s.time=e->effects; a->s.time2=e->skin>=0?e->skin:0;
        a->s.owner=i<=cap()?i:0;
        a->s.constantLight=e->ref;
        VectorScale(e->origin,qs.bank.scale,a->s.pos.trBase);
        VectorCopy(e->angles,a->s.apos.trBase);
        VectorCopy(a->s.pos.trBase,a->r.currentOrigin);
        VectorCopy(a->s.apos.trBase,a->r.currentAngles);
        VectorScale(e->mins,qs.bank.scale,a->r.mins);
        VectorScale(e->maxs,qs.bank.scale,a->r.maxs);
        if (shootable) {
            // Brush bounds can be map-relative. Give JA a local box so
            // saber range and network bounds use the trigger's position.
            vec3_t offset;
            VectorAdd(a->r.mins,a->r.maxs,offset);
            VectorScale(offset,0.5f,offset);
            VectorAdd(a->r.currentOrigin,offset,a->r.currentOrigin);
            VectorCopy(a->r.currentOrigin,a->s.pos.trBase);
            VectorSubtract(a->r.mins,offset,a->r.mins);
            VectorSubtract(a->r.maxs,offset,a->r.maxs);
        }
        a->r.contents=0;
        if (GQ_Jedi()) jaProxy(a,e,model);
        // A saved seat under Quake takeover has a replica instead of a JA
        // client. Respect the same party collision rule as jaFeedback.
        if (i<=cap() && qs.party.game.mode==Q1_COOP && !qs.party.game.blocking)
            a->r.contents=0;
        trap->LinkEntity((sharedEntity_t *)a);
    }
    qs.live=qs.world.entities;
}

static int clearShot(int seat,const vec3_t eye,const vec3_t to,int target) {
    q1_trace_t tr;
    vec3_t zero={0};
    if (!Q1_Trace(eye,to,zero,zero,seat+1,0,&tr)) return 0;
    return tr.hit==target || (tr.fraction>=1 && !tr.allsolid && !tr.startsolid);
}
static int isThreat(int seat,int i) {
    q1_entity_t *e=&qs.ed[i];
    if (!e->ref || !e->model || e->health<=0 || !e->damageable || !e->solid || i==seat+1) return 0;
    if (i<=cap()) return !campaign() && (qs.party.game.mode!=Q1_TDM || ((i-1)^seat)&1);
    return (e->flags&32) || !strncmp(e->classname,"monster_",8);
}
static int leader(int seat) {
    int i,k=0,all[Q1_SEATS];
    q1_member_t *m=&qs.party.members[seat];
    for (i=0;i<cap();i++) if (owner(i)>=0 && !qs.slots[owner(i)].bot &&
        qs.player[i].active && !qs.player[i].dead) {
        if (m->leader==qs.party.members[i].id) return i;
        all[k++]=i;
    }
    return k?all[seat%k]:-1;
}
/* Search the last visible position, then cycle through static arena landmarks.
 * Never track a hidden opponent's current coordinates. */
static int arenaGoal(int seat,const vec3_t origin,vec3_t goal) {
    int i,n=qs.world.entities;
    if (level.time<qs.seenUntil[seat] && Distance(origin,qs.lastSeen[seat])>48) {
        VectorCopy(qs.lastSeen[seat],goal);
        return 1;
    }
    qs.seenUntil[seat]=0;
    if (level.time>=qs.patrolUntil[seat] || Distance(origin,qs.patrolPoint[seat])<64) {
        int start=qs.patrolIndex[seat]?qs.patrolIndex[seat]:(seat*37)%n;
        for (i=1;i<=n;i++) {
            int j=(start+i)%n;
            q1_entity_t *e=&qs.ed[j];
            if (!e->ref || (strcmp(e->classname,"info_player_deathmatch") &&
                strncmp(e->classname,"item_",5) && strncmp(e->classname,"weapon_",7))) continue;
            if (Distance(origin,e->origin)<128) continue;
            VectorCopy(e->origin,qs.patrolPoint[seat]);
            qs.patrolIndex[seat]=j;
            qs.patrolUntil[seat]=level.time+6000;
            break;
        }
        if (i>n) return 0;
    }
    VectorCopy(qs.patrolPoint[seat],goal);
    return 1;
}
// A leader can stop below the surface. Break formation for breath before
// drowning. Allow more time to swim out from beneath a solid ceiling.
// The server program owns the air timer, including any protective pickups.
static int seekAir(int seat,const q1_entity_t *self,const q1_player_t *p,q1_usercmd_t *out) {
    float air;
    int refill;
    vec3_t eye,spot,top;
    q1_trace_t tr;
    if (p->water!=3) {
        if (qs.surfacing[seat] && setting("g_quakeDebug",0,0,2)>1)
            trap->Print("Q1 breathing seat=%d hp=%.0f water=%d\n",seat,p->health,p->water);
        if (qs.surfacing[seat]==2)Q1_NavRelease(seat);
        qs.surfacing[seat]=qs.checkAir[seat]=0;
        return 0;
    }
    if (!Q1_AirRemaining(seat,&air))return 0;
    // Take one breath before diving under a roof with a partly spent
    // air supply. Only use open water directly overhead. Don't divert
    // back to the entrance or repeat this stop on the same dive.
    refill=air>7.f && air<10.f && !qs.surfacing[seat] && level.time>=qs.refillAfter[seat] &&
        GQ_Jedi() && !GQ_Hybrid() && qs.party.members[seat].order<=2 &&
        self->velocity[2]<-32 && leader(seat)>=0;
    if (air>7.f && !qs.surfacing[seat] && !refill)return 0;
    if (!refill && air>4.5f && !qs.surfacing[seat] && GQ_Jedi() && !GQ_Hybrid() &&
        qs.party.members[seat].order<=2 && self->health>30) {
        // While swimming in formation through a pipe the closest air
        // can still be the entrance. Give a healthy moving follower
        // time to pass the midpoint even after the leader surfaces.
        // Follow and regroup need the same window as automatic pursuit.
        int human=leader(seat);
        // A brief collision with another swimmer just after refilling
        // should not send the party back down the entire passage.
        if (air>5.f && level.time<qs.refillAfter[seat])return 0;
        if (human>=0 && !qs.player[human].dead && VectorLengthSquared(self->velocity)>48*48)return 0;
    }
    if (level.time>=qs.checkAir[seat]) {
        int rise,clear=0;
        VectorAdd(self->origin,p->view,eye);
        VectorCopy(eye,spot);
        for (rise=8;rise<=392;rise+=12) {
            spot[2]=eye[2]+rise;
            if (!Q1_Trace(spot,spot,vec3_origin,vec3_origin,-1,2,&tr))break;
            if (tr.contents==-3)continue;
            if (tr.contents!=-1)break;
            VectorCopy(self->origin,top);
            top[2]+=rise;
            clear=Q1_Trace(self->origin,top,self->mins,self->maxs,seat+1,1,&tr) &&
                  !tr.allsolid && !tr.startsolid && tr.fraction==1;
            break;
        }
        qs.checkAir[seat]=level.time+240;
        if (refill) {
            if (!clear || rise<72 || rise>216)return 0;
            qs.refillAfter[seat]=level.time+12000;
        }
        if (!clear) {
            vec3_t dest;
            qs.checkAir[seat]=level.time+650;
            if (!Q1_NavAir(seat,dest)) {
                qs.surfacing[seat]=0;
                return 0;
            }
            if (qs.surfacing[seat]!=2 || Distance(dest,qs.airGoal[seat])>48) {
                qs.bankUntil[seat]=qs.chase[seat]=0;
                if (setting("g_quakeDebug",0,0,2)>1)
                    trap->Print("Q1 air route seat=%d remaining=%.2f to=%.0f,%.0f,%.0f hp=%.0f\n",
                                seat,air,dest[0],dest[1],dest[2],p->health);
            }
            VectorCopy(dest,qs.airGoal[seat]);
            qs.surfacing[seat]=2;
        } else if (!refill && air>4.5f && !qs.surfacing[seat])return 0;
        else if (qs.surfacing[seat]!=1) {
            Q1_NavRelease(seat);
            qs.bankUntil[seat]=qs.chase[seat]=0;
            qs.surfacing[seat]=1;
            if (setting("g_quakeDebug",0,0,2)>1)
                trap->Print("Q1 surfacing seat=%d remaining=%.2f rise=%d hp=%.0f\n",seat,air,rise,p->health);
        }
    }
    if (!qs.surfacing[seat])return 0;
    if (qs.surfacing[seat]==2) {
        q1_goal_t nav;
        if (!Q1_NavMove(seat,qs.airGoal[seat],0,-1,0,out,&nav)) {
            qs.surfacing[seat]=0;
            return 0;
        }
        if (level.time>=qs.navTrace[seat] && setting("g_quakeDebug",0,0,2)>1) {
            qs.navTrace[seat]=level.time+320;
            trap->Print("Q1 air swim seat=%d node=%d status=%d link=%d pos=%.1f,%.1f,%.1f "
                        "next=%.1f,%.1f,%.1f cmd=%.0f,%.0f,%.0f yaw=%.1f facing=%.1f\n",
                        seat,nav.id,nav.status,nav.link,self->origin[0],self->origin[1],self->origin[2],
                        nav.point[0],nav.point[1],nav.point[2],out->forward,out->side,out->up,
                        out->angles[YAW],p->angles[YAW]);
        }
        out->angles[PITCH]=0;
        return 1;
    }
    out->angles[PITCH]=0;
    out->up=200;
    return 1;
}
static int jumpGround(int seat,const vec3_t p);
static int regroup(int seat,int enemy,const vec3_t leaderPos,vec3_t goal) {
    jumpRun_t *r=&qs.run[seat];
    const q1_entity_t *self=&qs.ed[1+seat];
    q1_trace_t tr;
    vec3_t point,eye,source;
    int i,other;
    float best=1e6f;
    if(level.time<r->coverUntil && Distance(r->cover,leaderPos)<140 && jumpGround(seat,r->cover)) {
        VectorCopy(r->cover,goal);return 1;
    }
    if(enemy<0 || level.time<r->coverCheck)return 0;
    r->coverCheck=level.time+450;
    VectorCopy(qs.ed[enemy].origin,source);source[2]+=24;
    for(i=0;i<16;i++) {
        float score,angle=DEG2RAD(i*45.f),radius=i<8?64:108;
        VectorCopy(leaderPos,point);
        point[0]+=radius*cosf(angle);point[1]+=radius*sinf(angle);
        score=Distance(self->origin,point)+radius*.25f;
        if(score>=best || !jumpGround(seat,point) ||
           !Q1_Trace(leaderPos,point,self->mins,self->maxs,seat+1,1,&tr) ||
           tr.startsolid || tr.fraction<1)continue;
        VectorCopy(point,eye);eye[2]+=22;
        if(!Q1_Trace(source,eye,vec3_origin,vec3_origin,-1,2,&tr) || tr.startsolid || tr.fraction==1)continue;
        for(other=0;other<cap();other++)if(other!=seat && qs.run[other].coverUntil>level.time &&
            Distance(qs.run[other].cover,point)<40)break;
        if(other<cap())continue;
        best=score;VectorCopy(point,r->cover);
    }
    if(best>=1e6f)return 0;
    r->coverUntil=level.time+2400;VectorCopy(r->cover,goal);return 1;
}
static void think(int seat,q1_usercmd_t *out) {
    q1_member_t *m=&qs.party.members[seat];
    q1_entity_t *self=&qs.ed[1+seat];
    q1_player_t *p=&qs.player[seat];
    int i,human=leader(seat),best=-1;
    float near=1400,priority=1400;
    int pursuing=0,formation=0,riding=0,liftHelp=0;
    vec3_t eye,aim={0},diff,goal,move;
    memset(out,0,sizeof *out);
    VectorCopy(p->angles,out->angles);
    if (!p->active) return;
    if (p->dead) {
        Q1_NavRelease(seat);
        qs.bankUntil[seat]=qs.surfacing[seat]=qs.checkAir[seat]=0;
        qs.seenUntil[seat]=qs.patrolUntil[seat]=qs.chase[seat]=0;
        out->attack=(level.time/300)&1; return;
    }
    if (p->water) {
        q1_goal_t escape;
        if (Q1_NavEscape(seat,out,&escape)) {
            qs.chase[seat]=qs.seenUntil[seat]=0;
            if (GQ_Jedi() && !GQ_Hybrid() && owner(seat)>=0)
                jaSwimToBank(seat,self,p,&escape,out);
            if (level.time>=qs.navTrace[seat] && setting("g_quakeDebug",0,0,2)>1) {
                qs.navTrace[seat]=level.time+400;
                trap->Print("Q1 escape seat=%d water=%d hp=%.0f target=%.1f,%.1f,%.1f\n",
                    seat,p->water,p->health,escape.point[0],escape.point[1],escape.point[2]);
            }
            return;
        }
    }
    if (campaign() && seekAir(seat,self,p,out))return;
    if (campaign() && human>=0 && m->order<=2 && GQ_Jedi() && !GQ_Hybrid() &&
        !p->water && Q1_NavYieldLift(seat,out))return;
    if (p->water>=2) { out->up=320; out->jump=1; }
    VectorAdd(self->origin,p->view,eye);
    for (i=1;i<qs.world.entities;i++) if (isThreat(seat,i)) {
        float d;
        q1_entity_t *e=&qs.ed[i];
        vec3_t center;
        VectorAdd(e->mins,e->maxs,center); VectorMA(e->origin,.5f,center,center);
        VectorSubtract(center,eye,diff); d=VectorLength(diff);
        if (d>=1400) continue;
        if (m->order==6 && m->target==e->ref) d*=.1f;
        if (d>=priority || !clearShot(seat,eye,center,i)) continue;
        priority=d; near=VectorLength(diff); best=i; VectorCopy(center,aim);
    }
    if (best>=0) {
        VectorCopy(qs.ed[best].origin,qs.lastSeen[seat]);
        qs.seenFlying[seat]=qs.ed[best].flags&1;
        qs.seenUntil[seat]=level.time+2300;
        qs.patrolUntil[seat]=0;
        VectorSubtract(aim,eye,diff); vectoangles(diff,out->angles);
        out->attack=1;
        if (GQ_Jedi()) {
            out->forward=near>60?300:near<29?-90:0;
            out->attack=near<102;
            if (near>=102 && near<440 && ((level.time/1300+seat)&1) &&
                !(human>=0 && m->order<=2 && qs.recording[human].start &&
                  qs.recording[human].height>100)) out->impulse=101;
        } else {
            if (near<96) out->forward=-200;
            else if (p->weapon==4096 || (p->weapon==1 && !p->currentAmmo)) out->forward=320;
            if ((int)p->currentAmmo==0 && !out->forward) out->impulse=1;
        }
    }
    if (m->order==3 || m->order==10) { out->forward=out->side=0; return; }
    // Close enough for a corridor can still mean standing on the rear
    // edge of a train. Finish boarding and keep braking through turns.
    // Targets may still be attacked without steering off the deck.
    if (campaign() && human>=0 && m->order<=2 && GQ_Jedi() && !GQ_Hybrid()) {
        liftHelp=Q1_NavLiftHelp(seat,human);
    }
    riding=campaign() && human>=0 && m->order<=2 &&
        (Q1_NavOnTrain(seat,human) || Q1_NavCrossingSill(seat,human) ||
         liftHelp || (GQ_Jedi() && !GQ_Hybrid() && Q1_NavAtLift(seat,human)));
    if (m->order==5 || (m->order>=8 && m->order<=11)) { VectorCopy(m->mark,goal); }
    // Keep aiming and casting at a visible threat overhead, but don't
    // repeatedly reverse off the leader's bridge to chase a higher floor.
    // A focus order can still request pursuit across levels.
    else if (!riding && GQ_Jedi() && m->order!=2 && level.time<qs.seenUntil[seat] &&
             !(p->water==3 && campaign() && human>=0 && !m->order) &&
             (!campaign() || human<0 || (Distance(self->origin,qs.ed[human+1].origin)<320 &&
              // A flyer can cross a pit without using the party's stairs.
              // Keep attacking it from the group instead of backtracking
              // down the stairs to reach its last airborne position.
              Distance(qs.lastSeen[seat],qs.ed[human+1].origin)<
                  (qs.seenFlying[seat] && m->order!=6 ? 176 : 400) &&
              (m->order==6 || fabsf(self->origin[2]-qs.lastSeen[seat][2])<=80 ||
               fabsf(self->origin[2]-qs.ed[human+1].origin[2])>48)))) {
        VectorCopy(qs.lastSeen[seat],goal);
        pursuing=1;
        if (best<0 && Distance(self->origin,goal)<48) qs.seenUntil[seat]=0;
    } else if (human>=0 && campaign()) {
        q1_entity_t *h=&qs.ed[human+1];
        // A Jedi can pass above a different floor or leave a moving train
        // in midair. Aim at the last supported position until the leader
        // touches down, instead of running toward their airborne snapshot.
        int jumping=!(h->flags&512) && !qs.player[human].water && qs.footingUntil[human]>level.time;
        if (jumping)VectorCopy(qs.lastFooting[human],goal);
        else VectorCopy(h->origin,goal);
        if (!riding && !jumping && Distance(self->origin,h->origin)<190 && p->water<2 && qs.player[human].water<2 &&
            fabsf(self->origin[2]-h->origin[2])<36) {
            jumpRun_t *r=&qs.run[seat];
            // After a blind corner stay inside the leader's cover. A wide
            // formation can walk straight back into fire from the far bank.
            int regrouping=r->phase==4 && r->leader==human && level.time-r->started<14500 &&
                Distance(h->origin,r->flight.bank)<140;
            // A reloaded party no longer has a jump trail. Take cover
            // against distant shooters when the leader stops in the open.
            int exposed=GQ_Jedi() && !GQ_Hybrid() && owner(seat)>=0 && !p->water &&
                (self->flags&512) && (h->flags&512) && VectorLength(h->velocity)<35 &&
                ((best>=0 && near>440) || level.time<r->coverUntil);
            if((regrouping || exposed) && m->order<=2) {
                if(best>=0 && near>440)r->guardUntil=level.time+220;
                formation=regroup(seat,best,h->origin,goal);
                out->impulse=0;
            } else formation=Q1_NavEscort(seat,human,cap(),qs.player[human].angles[1],goal);
        }
        if (!jumping)goal[2]=h->origin[2];
        if(!riding && m->order<=2 && GQ_Jedi() && !GQ_Hybrid() &&
           qs.seenFlying[seat] && best>=0 && near>104 &&
           Distance(self->origin,goal)>150) {
            // Running backwards while casting loses the leader on bends.
            best=-1;out->attack=out->impulse=0;
        }
    } else if (best>=0) { VectorCopy(qs.ed[best].origin,goal); pursuing=1; }
    else if (!campaign() && arenaGoal(seat,self->origin,goal)) { pursuing=1; }
    else return;
    VectorSubtract(goal,self->origin,move);
    if (!pursuing && GQ_Jedi()) out->forward=out->side=0;
    if (!riding && fabsf(move[2])<(p->water>=2?16:36) && VectorLength(move)<(pursuing?58:formation?30:m->order?40:76)) {
        if (p->water>=2 && human>=0 && qs.player[human].water>=2 && !pursuing && !m->order) {
            out->jump=0;
            out->up=move[2]*8.f;
        }
        return;
    }
    if (riding || GQ_Jedi() || best<0 || near>240 || fabsf(move[2])>48) {
        q1_goal_t nav;
        out->forward=out->side=0;
        // A hit can make an intentional fall unsafe. Keep following the
        // leader on powered routes instead of losing the plan on a ledge.
        // A bot leading an all-Jedi party can also plan a powered crossing.
        int follow=campaign() && !pursuing && m->order<=2 &&
            (human>=0 || (GQ_Jedi() && !GQ_Hybrid() && owner(seat)>=0 && qs.slots[owner(seat)].bot));
        int flags=follow && p->health>15?Q1_FOLLOW_DROP:0;
        if (follow && liftHelp==2) flags|=Q1_FOLLOW_CAR;
        int slot=owner(seat);
        int moving;
        if (follow && slot>=0 && GQ_Jedi() && !GQ_Hybrid() && qs.slots[slot].bot &&
            !(g_forcePowerDisable.integer&(1<<FP_LEVITATION))) {
            const playerState_t *ps=&g_entities[slot].client->ps;
            if (ps->fd.forcePowerLevel[FP_LEVITATION]>=2 && (ps->fd.forcePowersKnown&(1<<FP_LEVITATION))) {
                flags|=Q1_FORCEJUMP;
                if (ps->fd.forcePower>=40 && ps->groundEntityNum!=ENTITYNUM_NONE &&
                    !ps->forceHandExtend && !ps->pm_time)flags|=Q1_JUMP_READY;
            }
        }
        moving=Q1_NavMove(seat,goal,flags,qs.chase[seat]-1,best>=0,out,&nav);
        // Reserve Force for healing during a critical-health descent.
        if (moving && follow && GQ_Jedi() && !GQ_Hybrid() && slot>=0 && qs.slots[slot].bot) {
            if (p->water && (nav.link&Q1_SWIM) && nav.point[2]>self->origin[2]+24)
                qs.slots[slot].bankExitUntil=level.time+1450;
            if (p->health<=15 && goal[2]<self->origin[2]-96 && out->impulse==101 &&
                g_entities[slot].client->ps.fd.forcePowerLevel[FP_HEAL] &&
                !(g_forcePowerDisable.integer&(1<<FP_HEAL)))out->impulse=0;
        }
        // Move off the lip rather than strafing along it under fire.
        // Check the whole hull and the dry landing before leaving the ground.
        if (moving && follow && (flags&Q1_FORCEJUMP) && qs.slots[slot].bankExitUntil>level.time &&
            (self->flags&512) && !p->water && best>=0 && near<180 && nav.status==1 &&
            !nav.link && fabsf(goal[2]-self->origin[2])<16) {
            vec3_t high,end,down;
            q1_trace_t tr;
            VectorSubtract(goal,self->origin,diff);diff[2]=0;
            if(VectorNormalize(diff)>92) {
                VectorCopy(self->origin,high);high[2]+=84;
                VectorMA(high,92,diff,end);
                VectorCopy(end,down);down[2]-=96;
                if(Q1_Trace(self->origin,high,self->mins,self->maxs,seat+1,1,&tr) &&
                   !tr.startsolid && !tr.allsolid && tr.fraction==1 &&
                   Q1_Trace(high,end,self->mins,self->maxs,seat+1,1,&tr) &&
                   !tr.startsolid && !tr.allsolid && tr.fraction==1 &&
                   Q1_Trace(end,down,self->mins,self->maxs,seat+1,1,&tr) &&
                   !tr.startsolid && !tr.allsolid && tr.fraction<1 && tr.hit==0 &&
                   tr.contents==-1 && tr.normal[2]>.85f && fabsf(tr.end[2]-goal[2])<12) {
                    vectoangles(diff,out->angles);
                    out->forward=320;out->side=out->attack=out->impulse=0;
                    out->jump=1;
                    qs.slots[slot].bankExitUntil=0;
                }
            }
        }
        // Don't drain the jump reserve on lightning during the run-up.
        if (moving && (flags&Q1_FORCEJUMP) && (nav.link&Q1_JUMP) &&
            out->impulse==101 && g_entities[slot].client->ps.fd.forcePower<55)
            out->impulse=0;
        // Save Force for protection when climbing out of water under
        // fire or passing a heavy melee threat on the way upstairs.
        if (moving && follow && (flags&Q1_FORCEJUMP) && best>=0 && near<440 &&
            qs.ed[best].classname &&
            ((p->water && p->water<=2 && goal[2]>self->origin[2]+18 &&
              (nav.link&Q1_SWIM) && (nav.point[2]>self->origin[2]+18 ||
               (goal[2]-self->origin[2]<72 && DistanceSquared(goal,self->origin)<240*240))) ||
             (!p->water && goal[2]>self->origin[2]+96 &&
              !strcmp(qs.ed[best].classname,"monster_demon1"))) &&
            g_entities[slot].client->ps.fd.forcePowerLevel[FP_PROTECT] &&
            !(g_forcePowerDisable.integer&(1<<FP_PROTECT))) {
            if(out->impulse==101)out->impulse=0;
            qs.run[seat].guardUntil=level.time+220;
        }
        // Vault a close melee blocker on the approach to water or a
        // shambler guarding a stair. Avoid jumping into nearby explosives.
        if (moving && follow && (flags&Q1_FORCEJUMP) && best>=0 &&
            near<132 && !p->water && (self->flags&512) && nav.status==1 &&
            (nav.link==0 || nav.link==Q1_STEP) && nav.source<0) {
            vec3_t high,end;
            q1_trace_t tr;
            int blocked=qs.ed[best].classname && !strcmp(qs.ed[best].classname,"monster_shambler") &&
                goal[2]>=self->origin[2]-8 && p->health<=55;
            int diving=near<80 && goal[2]<self->origin[2]-80 && p->health<=65 &&
                Q1_Trace(goal,goal,vec3_origin,vec3_origin,-1,2,&tr) && tr.contents==-3;
            VectorCopy(self->origin,high);high[2]+=72;
            VectorCopy(nav.point,end);end[2]+=72;
            if((diving || blocked) &&
               Q1_Trace(self->origin,high,self->mins,self->maxs,seat+1,1,&tr) &&
               !tr.startsolid && !tr.allsolid && tr.fraction==1 &&
               Q1_Trace(high,end,self->mins,self->maxs,seat+1,1,&tr) &&
               !tr.startsolid && !tr.allsolid && tr.fraction==1)out->jump=1;
        }
        // JA stops swimming at waist level. The next step can still be
        // above its 18-unit walking limit. Pulse jump to allow a fresh press.
        if (moving && GQ_Jedi() && !GQ_Hybrid() && p->water==1 && nav.status==1 &&
            (self->flags&512) && nav.point[2]-self->origin[2]>18 &&
            nav.point[2]-self->origin[2]<48 && (nav.link&(Q1_SWIM|Q1_STEP)) &&
            !(nav.link&(Q1_PLATFORM|Q1_HAZARD|Q1_DROP))) {
            out->jump=(level.time%800)<180;
            out->up=0;
        }
        if (GQ_Jedi() && !GQ_Hybrid() && owner(seat)>=0)
            jaSwimToBank(seat,self,p,&nav,out);
        qs.chase[seat]=nav.id+1;
        if (level.time>=qs.navTrace[seat]) {
            qs.navTrace[seat]=level.time+400;
            if (setting("g_quakeDebug",0,0,2)>1)
                trap->Print("Q1 steering seat=%d node=%d status=%d link=%d source=%d water=%d "
                            "pos=%.1f,%.1f,%.1f vel=%.1f,%.1f,%.1f next=%.1f,%.1f,%.1f "
                            "cmd=%.0f,%.0f,%.0f,%d yaw=%.1f pitch=%.1f goal=%.1f,%.1f,%.1f pursuit=%d formation=%d\n",seat,nav.id,nav.status,nav.link,
                            nav.source,p->water,self->origin[0],self->origin[1],self->origin[2],
                            self->velocity[0],self->velocity[1],self->velocity[2],nav.point[0],nav.point[1],
                            nav.point[2],out->forward,out->side,out->up,out->jump,out->angles[1],out->angles[0],
                            goal[0],goal[1],goal[2],pursuing,formation);
        }
        if ((!moving || nav.status==-3) && best<0 && !campaign()) {
            qs.seenUntil[seat]=qs.patrolUntil[seat]=0;
        }
        if ((!moving || nav.status==-3) && level.time>qs.orderUntil[seat]) {
            qs.orderUntil[seat]=level.time+10000;
            trap->Print("Q1 nav stalled seat=%d node=%d source=%d status=%d\n",seat,nav.id,nav.source,nav.status);
            if (m->order && human>=0)
                say(owner(human),nav.status==-4?"Companion stopped at a hazard.":"Companion blocked. Retrying the route.");
        }
    }
}
// A curving Force jump over a hazard has no straight graph edge. Learn
// the takeoff and bend only after a human has landed on permanent ground.
static int jumpGround(int seat,const vec3_t p) {
    const q1_entity_t *e=&qs.ed[1+seat];
    vec3_t a,b;q1_trace_t tr;
    VectorCopy(p,a);a[2]+=4;
    VectorCopy(p,b);b[2]-=10;
    return Q1_Trace(a,b,e->mins,e->maxs,seat+1,1,&tr) && !tr.startsolid &&
        tr.fraction<1 && tr.hit<=0 && tr.normal[2]>.7f && tr.contents==-1;
}
static void observeJump(int seat) {
    const q1_entity_t *e=&qs.ed[seat+1];
    jumpTrail_t *j=&qs.recording[seat];
    vec3_t diff,down;
    q1_trace_t tr;
    int slot=owner(seat);
    if(slot<0 || qs.slots[slot].bot || !onSeat(seat) || qs.player[seat].dead ||
       !qs.player[seat].active || qs.player[seat].water) {
        j->start=qs.crossing[seat].until=0;return;
    }
    if(!(e->flags&512)) {
        if(!j->start) {
            if(qs.footingUntil[seat]<level.time+2400 || e->velocity[2]<160)return;
            VectorCopy(e->velocity,j->dir);j->dir[2]=0;
            if(VectorNormalize(j->dir)<140)return;
            VectorCopy(qs.lastFooting[seat],j->lip);
            VectorCopy(j->lip,j->turn);
            j->start=level.time;j->height=0;
        }
        j->height=fmaxf(j->height,e->origin[2]-j->lip[2]);
        VectorSubtract(e->origin,j->turn,diff);
        if(DotProduct(diff,j->dir)>0)VectorCopy(e->origin,j->turn);
        return;
    }
    if(!j->start)return;
    j->start=0;
    VectorSubtract(j->turn,j->lip,diff);
    if(j->height>=200 && setting("g_quakeDebug",0,0,2)>1)
        trap->Print("Q1 arc check seat=%d height=%.0f bend=%.0f step=%.0f ground=%d/%d\n",
            seat,j->height,DotProduct(diff,j->dir),Distance(e->origin,j->lip),jumpGround(seat,j->lip),jumpGround(seat,e->origin));
    if(j->height<200 || DotProduct(diff,j->dir)<85 || Distance(j->turn,j->lip)>520 ||
       Distance(e->origin,j->lip)<210 || Distance(e->origin,j->lip)>440 ||
       fabsf(e->origin[2]-j->lip[2])>72 || !jumpGround(seat,j->lip) || !jumpGround(seat,e->origin))return;
    VectorSubtract(e->origin,j->lip,diff);
    if(fabsf(DotProduct(diff,j->dir))>110)return;
    VectorCopy(j->turn,down);down[2]=j->lip[2]-72;
    if(!Q1_Trace(down,down,vec3_origin,vec3_origin,-1,2,&tr) ||
       (tr.contents!=-5 && tr.contents!=-4))return;
    VectorCopy(e->origin,j->bank);
    j->until=level.time+35000;j->ready=level.time;
    qs.crossing[seat]=*j;
    if(setting("g_quakeDebug",0,0,2)>1)
        trap->Print("Q1 arc seat=%d lip=%.0f %.0f bend=%.0f %.0f land=%.0f %.0f height=%.0f\n",
            seat,j->lip[0],j->lip[1],j->turn[0],j->turn[1],j->bank[0],j->bank[1],j->height);
}
static void followJump(int slot,int seat,q1_usercmd_t *out) {
    int human=leader(seat),ground=qs.ed[seat+1].flags&512;
    const q1_entity_t *e=&qs.ed[seat+1];
    const playerState_t *ps=&g_entities[slot].client->ps;
    jumpRun_t *r=&qs.run[seat];
    jumpTrail_t *j;
    vec3_t approach,d,aim,cross;
    float along,offset,speed;
    if(human<0 || qs.party.members[seat].order>2 || qs.player[seat].dead || qs.player[seat].water ||
       qs.world.intermission || qs.world.pending || (g_forcePowerDisable.integer&(1<<FP_LEVITATION)) ||
       !(ps->fd.forcePowersKnown&(1<<FP_LEVITATION)) || ps->fd.forcePowerLevel[FP_LEVITATION]<3) {r->phase=0;return;}
    j=r->phase==3?&r->flight:&qs.crossing[human];
    if(r->phase!=3) {
        if(j->until<=level.time){r->phase=0;return;}
        if(r->stamp!=j->until || r->leader!=human){r->phase=0;r->stamp=j->until;r->leader=human;}
    }
    VectorSubtract(e->origin,j->lip,d);along=DotProduct(d,j->dir);
    VectorSubtract(j->bank,j->lip,cross);cross[2]=0;
    VectorMA(cross,-DotProduct(cross,j->dir),j->dir,cross);
    VectorNormalize(cross);offset=DotProduct(d,cross);
    if(r->phase==3 && !ground && level.time-r->started>3500) {
        r->phase=0;Q1_NavRelease(seat);return;
    }
    if(r->phase==3 && ground && level.time-r->started>360) {
        r->phase=4;Q1_NavRelease(seat);
        if(setting("g_quakeDebug",0,0,2)>1)
            trap->Print("Q1 arc landed seat=%d offset=%.0f pos=%.0f %.0f %.0f\n",seat,offset,e->origin[0],e->origin[1],e->origin[2]);
        return;
    }
    if(r->phase==4)return;
    VectorMA(j->lip,-90,j->dir,approach);
    if(r->phase!=3) {
        q1_trace_t tr;
        if(!ground || fabsf(d[2])>20 || VectorLength(d)>216 || offset>120 ||
           Distance(qs.ed[human+1].origin,j->lip)<180 || !jumpGround(seat,approach) ||
           !jumpGround(seat,j->bank)) {r->phase=0;return;}
        if(!Q1_Trace(e->origin,approach,e->mins,e->maxs,seat+1,1,&tr) || tr.startsolid || tr.fraction<1) {
            r->phase=0;return;
        }
        if(!r->phase) {
            float dist=Distance(e->origin,approach),step;
            VectorSubtract(approach,e->origin,aim);
            for(step=16;step<dist;step+=16) {
                vec3_t point;
                VectorMA(e->origin,step/dist,aim,point);
                if(!jumpGround(seat,point))return;
            }
            r->phase=1;
            if(setting("g_quakeDebug",0,0,2)>1)
                trap->Print("Q1 arc approach seat=%d force=%d along=%.0f side=%.0f\n",seat,ps->fd.forcePower,along,offset);
        }
    }
    memset(out,0,sizeof *out);
    speed=DotProduct(e->velocity,j->dir);
    if(r->phase==1) {
        VectorSubtract(approach,e->origin,aim);
        VectorMA(aim,-.08f,e->velocity,aim);aim[2]=0;
        if(Distance(approach,e->origin)<15 && fabsf(offset)<9 &&
           // Keep enough energy for a heal after a hit in flight.
           ps->fd.forcePower>=(qs.player[seat].health<80 && ps->fd.forcePowerLevel[FP_HEAL] &&
               !(g_forcePowerDisable.integer&(1<<FP_HEAL)) ? 70 : 45) &&
           !ps->pm_time && !ps->forceHandExtend && level.time>=j->ready) {
            q1_trace_t tr;
            int step;
            if(!Q1_Trace(e->origin,j->lip,e->mins,e->maxs,seat+1,1,&tr) ||
               tr.startsolid || tr.fraction<1)return;
            for(step=0;step<90;step+=16) {
                vec3_t point;
                VectorMA(j->lip,-step,j->dir,point);
                if(!jumpGround(seat,point))return;
            }
            r->phase=2;r->started=level.time;j->ready=level.time+1450;
        } else {
            vectoangles(aim,out->angles);
            out->forward=fminf(300,VectorLength(aim)*10);return;
        }
    }
    if(r->phase==2) {
        if(level.time-r->started>900 || (along>=-10 && (speed<150 || fabsf(offset)>14))) {
            r->phase=1;return;
        }
        VectorMA(j->lip,36,j->dir,aim);
        VectorSubtract(aim,e->origin,aim);
        if(along>=-10) {r->phase=3;r->started=level.time;r->flight=*j;}
    }
    if(r->phase==3) {
        out->jump=e->origin[2]-j->lip[2]<j->height-26 && e->velocity[2]>=0 && level.time-r->started<1750;
        // Air acceleration is limited. Brake the outward component before
        // the apex, easing off if an impact has already slowed the runner.
        if(along<20 && level.time-r->started<160)VectorCopy(j->dir,aim);
        else if(along>18 && speed>55) VectorMA(cross,-1.35f,j->dir,aim);
        else {
            VectorSubtract(j->bank,e->origin,aim);
            VectorMA(aim,-.38f,e->velocity,aim);
            if(along>0)VectorMA(aim,-100,j->dir,aim);
        }
    }
    aim[2]=0;vectoangles(aim,out->angles);out->forward=r->phase==3 && !ground?318:255;
    if(level.time>=r->trace && setting("g_quakeDebug",0,0,2)>1) {
        r->trace=level.time+160;
        trap->Print("Q1 arc run seat=%d phase=%d pos=%.0f %.0f %.0f speed=%.0f jump=%d force=%d\n",
            seat,r->phase,e->origin[0],e->origin[1],e->origin[2],speed,out->jump,ps->fd.forcePower);
    }
}
static void inputs(void) {
    int i;
    jaTriage(-1);
    for (i=0;i<cap();i++) {
        if(GQ_Jedi() && campaign() && !GQ_Hybrid())observeJump(i);
        if (!onSeat(i) || !qs.player[i].active || qs.player[i].dead || qs.player[i].water) {
            qs.footingUntil[i]=0;
        } else if (qs.ed[1+i].flags&512) {
            VectorCopy(qs.ed[1+i].origin,qs.lastFooting[i]);
            qs.footingUntil[i]=level.time+2600;
        }
    }
    for (i=0;i<cap();i++) if (onSeat(i) && qs.player[i].active) {
        int slot=owner(i);
        q1_usercmd_t input;
        memset(&input,0,sizeof input);
        VectorCopy(qs.player[i].angles,input.angles);
        if (GQ_Jedi() && slot>=0) jaPose(slot,i);
        if (slot>=0 && !qs.slots[slot].bot) {
            gclient_t *cl=g_entities[slot].client;
            usercmd_t *cmd=&cl->pers.cmd;
            if (level.time-cl->lastCmdTime<500 && !qs.slots[slot].reset) {
                int d;
                for (d=0;d<2;d++) input.angles[d]=AngleNormalize180(SHORT2ANGLE(
                       (cmd->angles[d]+cl->ps.delta_angles[d])&65535));
                input.angles[0]=fminf(80.f,fmaxf(-70.f,input.angles[0]));
                input.angles[2]=0;
                input.forward=cmd->forwardmove*(400.f/127);
                input.side=cmd->rightmove*(350.f/127);
                input.up=cmd->upmove*(200.f/127);
                input.jump=cmd->upmove>10;
                input.attack=(cmd->buttons&BUTTON_ATTACK)!=0;
                input.impulse=qs.slots[slot].impulse;
                qs.slots[slot].impulse=0;
            }
        } else if (!qs.world.intermission && (slot>=0 || setting("g_quakeTakeover",1,0,1))) {
            if (qs.botUpdate[i]<=level.time) {
                think(i,&qs.botInput[i]);
                qs.botUpdate[i]=level.time+80;
            }
            input=qs.botInput[i];
            /* Lightning is a held JA button. A one-tick impulse can disappear
             * before the next native move when two QC ticks run per frame. */
            if (!GQ_Jedi() || input.impulse!=101) qs.botInput[i].impulse=0;
        }
        if (GQ_Jedi() && slot>=0) {
            if (qs.slots[slot].bot) {
                if(campaign() && !GQ_Hybrid())followJump(slot,i,&input);
                jaBot(slot,i,&input);
            }
            jaInteract(slot,i,&g_entities[slot].client->pers.cmd);
            input.impulse=0;
        }
        Q1_Input(i,&input);
    }
}
static void readiness(int force) {
    int i,n=0,ready=0,initiator=0,policy;
    if (qs.world.pending!=1) return;
    policy=setting("g_quakeExitPolicy",0,0,2);
    for (i=0;i<level.maxclients;i++) {
        connection_t *c=&qs.slots[i];
        if (!force && (c->loading || c->state==Q1_WAIT)) return;
        if (c->state==Q1_PLAY && !c->bot) {
            n++;
            if (c->ready) {
                ready++;
                if (c->seat==qs.world.exitSeat) initiator=1;
            }
        }
    }
    if (!force && (!n || (ready!=n && !(policy==1 && 2*ready>n) && !(policy==2 && initiator)))) return;
    if (!qs.party.practice && !checkpoint("transition",1)) {
        tellAll("Cannot save the transition. Resolve the storage error or cancel."); return;
    }
    for (i=0;i<level.maxclients;i++) qs.slots[i].ready=0;
    trap->SendServerCommand(-1,"q1exit \"\"");
    if (!Q1_Confirm(1)) { qs.err=1; trap->Print("Q1 exit failed %s\n",Q1_Error()); }
    else {
        // The exit touch can schedule its camera for a later program tick.
        // Clear held attacks and give that callback time to run. A rejected
        // trigger still permits ordinary pursuit once this brief delay ends.
        for (i=0;i<cap();i++) {
            memset(&qs.botInput[i],0,sizeof qs.botInput[i]);
            qs.botUpdate[i]=level.time+500;
        }
    }
    readWorld(0);
}
static void report(int slot) {
    say(slot,va("%s mode=%d profile=%d skill=%d capacity=%d humans=%d seq=%d time=%.2f keys=%d flags=%d kills=%d/%d secrets=%d/%d track=%d edicts=%d visible=%d pending=%d dest=%s",
        qs.bank.alias,qs.party.game.mode,qs.party.game.rules,qs.world.skill,cap(),people(),
        qs.party.sequence,qs.world.time,qs.world.keys,qs.world.flags,qs.world.kills,qs.world.monsters,
        qs.world.secrets,qs.world.totalSecrets,qs.world.track,qs.world.entities,qs.visible,
        qs.world.pending,qs.world.destination));
}
static void roster(int slot) {
    int i;
    report(slot);
    for (i=0;i<cap();i++) if (onSeat(i)) {
        q1_entity_t *e=&qs.ed[i+1];
        q1_player_t *p=&qs.player[i];
        say(slot,va("member=%d seat=%d slot=%d %s %s pos=%.2f,%.2f,%.2f yaw=%.1f pitch=%.1f hp=%.0f armor=%.0f items=%d ammo=%.0f water=%d order=%d",
            qs.party.members[i].id,i,owner(i),qs.party.members[i].label,
            owner(i)<0?"away":qs.slots[owner(i)].bot?"bot":"human",e->origin[0],e->origin[1],e->origin[2],
            p->angles[1],p->angles[0],p->health,p->armor,p->items,p->currentAmmo,p->water,qs.party.members[i].order));
    }
}
void GQ_Frame(void) {
    int i,n,steps=0,start=trap->Milliseconds(),dt=level.time-level.previousTime;
    if (!qs.active || qs.moving) return;
    drainBots();
    G_UpdateCvars();
    G_CheckBotSpawn();
    for (i=0;i<level.maxclients;i++) {
        connection_t *c=&qs.slots[i];
        if ((c->state==Q1_WAIT || c->loading) && level.time>c->deadline) {
            c->state=0; c->loading=0;
            trap->DropClient(i,"Q1 protocol 1 required. Rebuild the map and profile using MapForge.");
        } else if (c->state==Q1_SYNC && level.time>=c->lastInput) {
            admit(i); c->lastInput=level.time+750;
        }
    }
    fill();
    n=people();
    if (qs.lastHumans && !n && campaign() && setting("g_quakeAutoSave",1,0,1)) checkpoint("continue",1);
    qs.lastHumans=n;
    qs.paused=!n && campaign() && !setting("g_quakeBotTest",0,0,1) && setting("g_quakePauseEmpty",1,0,1);
    if (!qs.startSaved && (n || setting("g_quakeBotTest",0,0,1))) {
        if (campaign() && !qs.party.practice) checkpoint("level",1);
        qs.startSaved=1;
    }
    if (!qs.err && !qs.paused) {
        readiness(0);
        if (!qs.world.pending) {
            inputs();
            if (dt>250) { qs.dropped+=dt-250; dt=250; }
            if (dt>0) qs.elapsed+=dt*Q1_TICKS;
            while (qs.elapsed>=1000 && steps<18) {
                qs.elapsed-=1000;
                if (!Q1_Step()) {
                    qs.err=1;
                    trap->Print("Q1 runtime error %s\n",Q1_Error());
                    tellAll("Simulation paused. Check the server log and restore a valid checkpoint.");
                    break;
                }
                steps++; qs.stepCount++;
                Q1_State(&qs.world);
                if (qs.world.pending) { qs.elapsed=0; break; }
            }
        }
        if (!qs.err) {
            readWorld(1);
            events(0);
            music();
            if (qs.world.pending==2) transition();
        }
    }
    if (!qs.err) {
        for (i=0;i<cap();i++) if (owner(i)>=0) {
            if (GQ_Jedi()) jaFeedback(owner(i),i);
            else feedback(owner(i),i);
        }
        sessionStatus();
        proxies();
    }
    if (level.time>=qs.nextReport && setting("g_quakeDebug",0,0,2)) {
        roster(-1);
        qs.nextReport=level.time+1000;
    }
    qs.tickCost=trap->Milliseconds()-start;
    if (qs.tickCost>qs.peak) qs.peak=qs.tickCost;
}

static void order(int slot,const char *op,const char *to) {
    static const char *names[]={"cancel","follow","regroup","hold","cover","defend","focus",
        "assist","switch","lift","wait","collect"};
    int seat=qs.slots[slot].seat,n=0,i,k;
    vec3_t eye,dir,end,zero={0};
    q1_trace_t tr;
    for (k=0;k<ARRAY_LEN(names);k++) if (!Q_stricmp(op,names[k])) break;
    if (k==ARRAY_LEN(names)) {
        say(slot,"Orders include follow, regroup, hold, cover, defend, focus, assist, switch, lift, wait, collect, cancel.");
        return;
    }
    VectorAdd(qs.ed[seat+1].origin,qs.player[seat].view,eye);
    AngleVectors(qs.player[seat].angles,dir,NULL,NULL);
    VectorMA(eye,1536,dir,end);
    if (!Q1_Trace(eye,end,zero,zero,seat+1,0,&tr)) return;
    if (k==6 && (tr.hit<=0 || !isThreat(seat,tr.hit))) { say(slot,"Focus requires a visible hostile."); return; }
    for (i=0;i<cap();i++) if (onSeat(i) && (owner(i)<0 || qs.slots[owner(i)].bot)) {
        q1_member_t *m=&qs.party.members[i];
        if (*to && Q_stricmp(to,"all") && atoi(to)!=m->id) continue;
        m->order=k; m->leader=k?qs.party.members[seat].id:0;
        qs.seenUntil[i]=qs.patrolUntil[i]=0;
        Q1_NavRelease(i); qs.chase[i]=0;
        m->target=tr.hit>0?qs.ed[tr.hit].ref:0;
        VectorCopy(tr.end,m->mark);
        qs.botUpdate[i]=0; ++n;
    }
    tellAll(va("%d companions acknowledged %s",n,names[k]));
}
static void resume(const char *slot,int mode) {
    q1_party_t saved;
    if (!prepare(slot,mode,&saved) || saved.transition) return;
    queueMap(saved.alias,mode,slot,qs.active && !strcmp(qs.party.campaign,saved.campaign));
}
int GQ_Command(int slot,const char *cmd) {
    char a[128],b[128],d[128];
    int i,admin=slot<0 || (slot<level.maxclients && g_entities[slot].client &&
        g_entities[slot].client->pers.localClient && !(g_entities[slot].r.svFlags&SVF_BOT));
    connection_t *c=slot>=0 && slot<level.maxclients?&qs.slots[slot]:NULL;
    if (!Q_stricmp(cmd,"q1ack")) {
        if (!qs.active || !c || c->state!=Q1_WAIT) return 1;
        arg(1,a,sizeof a); arg(2,b,sizeof b); arg(3,d,sizeof d);
        if (strcmp(a,qs.bank.alias) || strcmp(b,qs.bank.hash) || atoi(d)!=qs.epoch) {
            trap->DropClient(slot,va("Q1 content mismatch. Rebuild %s and %s with MapForge.",qs.bank.group,qs.bank.alias));
            return 1;
        }
        c->state=Q1_SYNC;
        trap->Print("Q1 synchronized slot=%d epoch=%d\n",slot,qs.epoch);
        admit(slot);
        if (c->state!=Q1_PLAY) say(slot,"Spectating. The host can use quake_claim with your client number and member ID.");
        else say(slot,"Content matches. Use quake_party for status and quake_ready at an exit.");
        return 1;
    }
    if (Q_stricmpn(cmd,"quake_",6)) {
        if (!qs.active || !c) return 0;
        /* Never let the native client command table respawn or move a VM pawn. */
        if (GQ_Jedi() && (!Q_stricmp(cmd,"team") || !Q_stricmp(cmd,"kill") ||
            !Q_stricmp(cmd,"duel") || !Q_stricmp(cmd,"callvote"))) return 1;
        return (GQ_Classic() || c->state!=Q1_PLAY) && Q_stricmp(cmd,"say") && Q_stricmp(cmd,"say_team") &&
            Q_stricmp(cmd,"tell") && Q_stricmp(cmd,"score") && Q_stricmp(cmd,"disconnect");
    }
    arg(1,a,sizeof a); arg(2,b,sizeof b);
    if (!qs.home[0]) trap->Cvar_VariableStringBuffer("fs_homepath",qs.home,sizeof qs.home);
    if (!Q_stricmp(cmd,"quake_hostCoop") || !Q_stricmp(cmd,"quake_newGame") || !Q_stricmp(cmd,"quake_loadMap")) {
        int mode=!Q_stricmp(cmd,"quake_hostCoop")?Q1_COOP:Q1_SOLO;
        if (!admin) return 1;
        if (!BG_Q1Manifest(&nextBank,a,1)) { say(slot,"Select an installed private map and media bank."); return 1; }
        trap->Cvar_Set("g_quakePractice",!Q_stricmp(cmd,"quake_loadMap")?"1":"0");
        queueMap(a,mode,"",0); return 1;
    }
    if (!Q_stricmp(cmd,"quake_resumeCoop") || !Q_stricmp(cmd,"quake_continue")) {
        if (admin) resume(*a?a:"continue",!Q_stricmp(cmd,"quake_resumeCoop")?Q1_COOP:Q1_SOLO);
        return 1;
    }
    if (!qs.active) { say(slot,"No local Quake campaign is active."); return 1; }
    if (!Q_stricmp(cmd,"quake_party")) { roster(slot); return 1; }
    if (!Q_stricmp(cmd,"quake_navReport")) {
        q1_nav_stats_t nav;
        if (Q1_NavStats(&nav))
            say(slot,va("Nodes %d, directed links %d, searches %d, failures %d, visited %d, peak %.2f ms",
                nav.nodes,nav.edges,nav.searches,nav.failed,nav.expanded,nav.peakMs));
        else say(slot,"No verified graph for this map.");
        return 1;
    }
    if (!Q_stricmp(cmd,"quake_contentStatus") || !Q_stricmp(cmd,"quake_entityReport") ||
        !Q_stricmp(cmd,"quake_musicStatus")) { report(slot); return 1; }
    if (c && c->state==Q1_PLAY) {
        if (!Q_stricmp(cmd,"quake_weapon") && !GQ_Jedi()) {
            int v=atoi(a);
            if ((v>=1 && v<=10) || v==12 || v==225) c->impulse=v;
            return 1;
        }
        if (!Q_stricmp(cmd,"quake_botOrder") && qs.party.game.mode==Q1_COOP) { order(slot,a,b); return 1; }
        if (!Q_stricmp(cmd,"quake_ready") && qs.world.pending==1) {
            c->ready=1;
            tellAll(va("Member %d is ready for %s",qs.party.members[c->seat].id,qs.world.destination));
            return 1;
        }
    }
    if (!Q_stricmp(cmd,"quake_cancel") && qs.world.pending==1 && (admin || (c && c->state==Q1_PLAY))) {
        Q1_Confirm(0); Q1_State(&qs.world);
        for (i=0;i<level.maxclients;i++) qs.slots[i].ready=0;
        trap->SendServerCommand(-1,"q1exit \"\"");
        tellAll("Exit cancelled."); return 1;
    }
    if (!admin) { say(slot,"Host access required."); return 1; }
    if (!Q_stricmp(cmd,"quake_claim")) {
        int who=atoi(a),id=atoi(b);
        if (*a && *b && who>=0 && who<level.maxclients && qs.slots[who].state==Q1_SYNC && !qs.slots[who].bot)
            for (i=0;i<cap();i++) if (id>0 && qs.party.members[i].id==id && bindSeat(who,i)) return 1;
        say(slot,"Use quake_claim <synchronized spectator number> <unclaimed member ID>.");
    } else if (!Q_stricmp(cmd,"quake_save") || !Q_stricmp(cmd,"quake_quicksave")) {
        if (!checkpoint(*a?a:"quick",0)) say(slot,"Save unavailable. Use a campaign and an alphanumeric slot name.");
    } else if (!Q_stricmp(cmd,"quake_load") || !Q_stricmp(cmd,"quake_quickload") || !Q_stricmp(cmd,"quake_restart")) {
        resume(!Q_stricmp(cmd,"quake_restart")?"level":*a?a:"quick",qs.party.game.mode);
    } else if (!Q_stricmp(cmd,"quake_forceExit")) readiness(1);
    else if (!Q_stricmp(cmd,"quake_ready") && qs.world.pending==1) readiness(1);
    else say(slot,"Unknown command or invalid session state.");
    return 1;
}
