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
    int wasDead, lastHealth, useAfter;
    int gripRef,gripUntil,gripPulse;
    float gripZ;
} connection_t;
typedef struct {
    int ref, index, changed;
} replica_t;
typedef struct {
    int active, pending, frozen, elapsed, moving, paused, lastUpdate, fillNext, startSaved;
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
    if (!mode[0] || !Q_stricmp(mode,"off") || Q_stricmpn(map,"q1_",3)) return;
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
        const char *info=G_GetBotInfoByNumber((i+n)%count);
        const char *name=info?Info_ValueForKey(info,"name"):NULL;
        if (BG_Q1Name(name,64)) {
            trap->SendConsoleCommand(EXEC_APPEND,va("addbot %s 3 free 0 Ranger%d\n",name,n+1));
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
        gentity_t *a=p->index?&g_entities[p->index]:NULL;
        if (GQ_Jedi() && i<=cap() && owner(i-1)>=0) model=0;
        if (a && (a->s.generic1!=Q1_PRESENT || !a->inuse)) { a=NULL; p->index=0; }
        if (!model) {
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
        a->r.contents=0;
        if (GQ_Jedi()) jaProxy(a,e,model);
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
static void think(int seat,q1_usercmd_t *out) {
    q1_member_t *m=&qs.party.members[seat];
    q1_entity_t *self=&qs.ed[1+seat];
    q1_player_t *p=&qs.player[seat];
    int i,human=leader(seat),best=-1;
    float near=1400;
    vec3_t eye,aim={0},diff,goal,dir,side,move;
    memset(out,0,sizeof *out);
    VectorCopy(p->angles,out->angles);
    if (!p->active) return;
    if (p->dead) { Q1_NavRelease(seat); out->attack=(level.time/300)&1; return; }
    if (p->water>=2) { out->up=320; out->jump=1; }
    VectorAdd(self->origin,p->view,eye);
    for (i=1;i<qs.world.entities;i++) if (isThreat(seat,i)) {
        float d;
        q1_entity_t *e=&qs.ed[i];
        vec3_t center;
        VectorAdd(e->mins,e->maxs,center); VectorMA(e->origin,.5f,center,center);
        VectorSubtract(center,eye,diff); d=VectorLength(diff);
        if (m->order==6 && m->target==e->ref) d*=.1f;
        if (d>=near || !clearShot(seat,eye,center,i)) continue;
        near=d; best=i; VectorCopy(center,aim);
    }
    if (best>=0) {
        VectorSubtract(aim,eye,diff); vectoangles(diff,out->angles);
        out->attack=1;
        if (GQ_Jedi()) {
            out->forward=near>60?300:near<29?-90:0;
            out->attack=near<102;
            if (near>=102 && near<440 && ((level.time/1300+seat)&1)) out->impulse=101;
        } else {
            if (near<96) out->forward=-200;
            else if (p->weapon==4096 || (p->weapon==1 && !p->currentAmmo)) out->forward=320;
            if ((int)p->currentAmmo==0 && !out->forward) out->impulse=1;
        }
    }
    if (m->order==3 || m->order==10) return;
    if (m->order==5 || (m->order>=8 && m->order<=11)) { VectorCopy(m->mark,goal); }
    else if (human>=0 && campaign()) {
        q1_entity_t *h=&qs.ed[human+1];
        VectorCopy(h->origin,goal);
        if (Distance(self->origin,h->origin)<190) {
            AngleVectors(qs.player[human].angles,dir,side,NULL);
            VectorMA(goal,-72,dir,goal);
            VectorMA(goal,(seat&1)?48.f:-48.f,side,goal);
        }
        goal[2]=h->origin[2];
    } else if (best>=0) { VectorCopy(aim,goal); }
    else return;
    VectorSubtract(goal,self->origin,move);
    if (VectorLength(move)<(m->order?40:76)) return;
    if (best<0 || near>240) {
        q1_goal_t nav;
        int moving=Q1_NavMove(seat,goal,0,qs.chase[seat]-1,best>=0,out,&nav);
        qs.chase[seat]=nav.id+1;
        if ((!moving || nav.status==-3) && level.time>qs.orderUntil[seat]) {
            qs.orderUntil[seat]=level.time+10000;
            trap->Print("Q1 nav stalled seat=%d node=%d source=%d status=%d\n",seat,nav.id,nav.source,nav.status);
            if (m->order && human>=0)
                say(owner(human),nav.status==-4?"Companion stopped at a hazard.":"Companion blocked. Retrying the route.");
        }
    }
}
static void inputs(void) {
    int i;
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
        } else if (slot>=0 || setting("g_quakeTakeover",1,0,1)) {
            if (qs.botUpdate[i]<=level.time) {
                think(i,&qs.botInput[i]);
                qs.botUpdate[i]=level.time+80;
            }
            input=qs.botInput[i]; qs.botInput[i].impulse=0;
        }
        if (GQ_Jedi() && slot>=0) {
            if (qs.slots[slot].bot) jaBot(slot,i,&input);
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


