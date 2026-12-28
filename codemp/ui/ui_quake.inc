/* GPL-2.0. Local library and party panel. Uses the same 640x480 canvas, menu
 * fonts, catcher and cursor as the rest of the MP UI. All launch names and
 * console arguments cross a strict allow list, including names from packages. */
#include "../quake/store.h"
int UIQ_Checkpoint(const char *home,const char *slot,int mode,q1_party_t *out);
int UIQ_Slots(const char *home,int mode,char slots[][33],int capacity);
static const char *qTabs[]={"Play","Host","Join","Saves","Squad","Settings","Library"};
static const char *qSessions[]={"Solo","Host co-op","Solo with companions","Practice","Deathmatch","Team deathmatch"};
static const char *qModes[]={"solo","coop","coop","solo","dm","tdm"};
static const char *qRules[]={"Classic","Jedi Academy","Hybrid  /  Saber"};
static const char *qRuleIds[]={"classic","ja","hybrid"};
static const char *qSkills[]={"Easy","Normal","Hard","Nightmare"};
static const char *qExit[]={"Everyone","Majority","Initiator","Immediate"};
static const char *qOrders[]={"Follow me","Regroup","Hold position","Cover","Defend here","Focus target",
                              "Assist","Use switch","Board lift","Wait","Collect item","Cancel order"};
static const char *qOrdersId[]={"follow","regroup","hold","cover","defend","focus","assist","switch","lift","wait","collect","cancel"};
enum { QP_PLAY,QP_HOST,QP_JOIN,QP_SAVES,QP_SQUAD,QP_SETTINGS,QP_LIBRARY };
enum { QR_CYCLE,QR_TEXT,QR_ACT,QR_INFO };
enum { QA_START,QA_CONTINUE,QA_SWAP,QA_CONNECT,QA_BROWSER,QA_SAVE,QA_LOAD,QA_RESTART,QA_READY,QA_CANCEL,
       QA_PARTY,QA_ORDER,QA_REFRESH,QA_NAV,QA_REPORT,QA_CLAIM,QA_RESPAWN,QA_RESCAN,QA_BACK,QA_NEXT };
typedef struct {
    char alias[48],group[24],map[48],hash[65],campaign[65];
    float scale;
    int logic,groupId;
} qmenuMap_t;
typedef struct { char id[24],title[56];int first,count,start,media,music; } qmenuGroup_t;
typedef struct {
    char title[48],value[112],hint[128];
    int type,code,*number,low,high;
    char *edit;
    int limit;
} qmenuRow_t;
static struct {
    int open,live,host,tab,sel,num,editing,session,rules,skill,group,map,activeMode;
    int seats,reserve,fill,ff,block,join,fixed,takeover,exit,pause,respawn,confirm,underlay;
    int which,member,order,target,client,claim,sound,music,overlay,third,changed;
    char address[96],password[64],name[33],note[160],home[MAX_OSPATH],active[48],origin[48];
    char slots[2][128][33];
    int slotCount[2],slot,slotMode,cacheSlot,cacheMode,valid;
    q1_party_t saved;
    qmenuMap_t maps[2048];
    qmenuGroup_t groups[128];
    int nmap,ngroup;
    qmenuRow_t rows[12];
} qm;
static const char *qNames="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-";
static int qValid(const char *s,int size) {
    return s && s[0] && (int)strlen(s)<size && strspn(s,qNames)==strlen(s);
}
static int qCmp(const void *a,const void *b) {
    const qmenuMap_t *m=(const qmenuMap_t*)a,*n=(const qmenuMap_t*)b;
    int d=strcmp(m->group,n->group);
    if (!d && m->scale!=n->scale) return m->scale>n->scale?1:-1;
    return d?d:strcmp(m->alias,n->alias);
}
static const char *qTitle(const char *group) {
    const char *p=group+2;
    if (strlen(group)<3 || group[1]!='_') return group;
    if (!strcmp(p,"id1")) return "Quake";
    if (!strcmp(p,"hipnotic")) return "Scourge of Armagon";
    if (!strcmp(p,"rogue")) return "Dissolution of Eternity";
    if (!strcmp(p,"dopa")) return "Dimension of the Past";
    if (!strcmp(p,"mg1")) return "Dimension of the Machine";
    if (!strcmp(p,"mg3")) return "Dawn of the Machine";
    return p;
}
static void qScan(void) {
    static char list[128*1024],audio[4096];
    int i,n=trap->FS_GetFileList("q1data","qmf",list,sizeof list);
    char *file=list;
    qm.ngroup=qm.nmap=0;
    for (i=0;i<n && qm.nmap<ARRAY_LEN(qm.maps);i++) {
        qmenuMap_t *m=&qm.maps[qm.nmap];
        char path[MAX_QPATH],text[514];
        fileHandle_t f=0;
        int len=(int)strlen(file),size;
        if (len<=7 || len-4>=(int)sizeof(m->alias) || Q_stricmpn(file,"q1_",3) ||
            Q_stricmp(file+len-4,".qmf")) { file+=len+1; continue; }
        Q_strncpyz(m->alias,file,len-3);
        file+=len+1;
        if (!qValid(m->alias,sizeof m->alias)) continue;
        Com_sprintf(path,sizeof path,"q1data/%s.qmf",m->alias);
        size=trap->FS_Open(path,&f,FS_READ);
        if (!f) continue;
        if (size>0 && size<=512) {
            trap->FS_Read(text,size,f);
            text[size]=0;
            if (sscanf(text,"Q1M1 %23s%47s%f%64s%64s%d",m->group,m->map,&m->scale,m->hash,m->campaign,&m->logic)==6 &&
                qValid(m->group,sizeof m->group) && qValid(m->map,sizeof m->map) &&
                strlen(m->hash)==64 && strlen(m->campaign)==64 && m->scale>=.5f && m->scale<=4) qm.nmap++;
        }
        trap->FS_Close(f);
    }
    qsort(qm.maps,qm.nmap,sizeof(qm.maps[0]),qCmp);
    for (i=0;i<qm.nmap;i++) {
        qmenuMap_t *m=&qm.maps[i];
        qmenuGroup_t *g;
        if (!i || strcmp(qm.maps[i-1].group,m->group)) {
            fileHandle_t f=0;
            if (qm.ngroup==ARRAY_LEN(qm.groups)) { qm.nmap=i; break; }
            g=&qm.groups[qm.ngroup++];
            memset(g,0,sizeof *g);
            Q_strncpyz(g->id,m->group,sizeof g->id);
            Com_sprintf(g->title,sizeof g->title,"%s  /  %s",m->group[0]=='o'?"Original":m->group[0]=='r'?"Rerelease":"Local",qTitle(m->group));
            g->first=g->start=i;
            g->media=trap->FS_Open(va("q1data/%s.qma",g->id),&f,FS_READ)>0;
            if (f) trap->FS_Close(f);
            g->music=trap->FS_GetFileList(va("music/q1/%s",g->id),"mp3",audio,sizeof audio);
        }
        g=&qm.groups[qm.ngroup-1];
        m->groupId=qm.ngroup-1;
        g->count++;
        if ((!strcmp(m->map,"start") || !strcmp(m->map,"hipstart")) &&
            (strcmp(qm.maps[g->start].map,m->map) || m->scale<qm.maps[g->start].scale)) g->start=i;
    }
    qm.group=qm.map=0;
    for (i=0;i<qm.ngroup;i++) if (!strcmp(qm.groups[i].id,"o_id1")) qm.group=i;
    if (qm.ngroup) qm.map=qm.groups[qm.group].start;
    for (i=0;i<qm.nmap;i++) if (!strcmp(qm.maps[i].alias,qm.active)) { qm.group=qm.maps[i].groupId; qm.map=i; }
}
static void qSlots(void) {
    int i;
    for (i=0;i<2;i++) qm.slotCount[i]=UIQ_Slots(qm.home,i,qm.slots[i],ARRAY_LEN(qm.slots[i]));
    qm.slot=0;
    qm.cacheMode=qm.cacheSlot=-1;
}
static void qOpen(void) {
    char session[256],hash[65];
    int capacity,rules,epoch;
    memset(&qm,0,sizeof qm);
    trap->Cvar_VariableStringBuffer("fs_homepath",qm.home,sizeof qm.home);
    qm.live=trap->GetConfigString(26,session,sizeof session) &&
        sscanf(session,"Q1V1 %47s%64s%d%d%d%d",qm.active,hash,&qm.activeMode,&rules,&capacity,&epoch)==6;
    qm.host=qm.live && trap->Cvar_VariableValue("sv_running")>0;
    qm.seats=qm.fill=4; qm.reserve=1; qm.skill=1; qm.join=qm.takeover=qm.pause=1;
    qm.session=1; qm.rules=Q1_JA; qm.client=1; qm.claim=2; qm.target=0;
    if (qm.live && rules>=Q1_CLASSIC && rules<=Q1_HYBRID) {
        qm.rules=rules;
        qm.seats=Com_Clampi(1,Q1_SEATS-1,capacity);
        qm.fill=Com_Clampi(0,qm.seats,qm.fill);
    }
    qm.sound=(int)(trap->Cvar_VariableValue("s_volume")*10+.5f);
    qm.music=(int)(trap->Cvar_VariableValue("s_musicvolume")*10+.5f);
    qm.overlay=!!trap->Cvar_VariableValue("cg_q1Debug");
    qm.third=!!trap->Cvar_VariableValue("cg_thirdPerson");
    Q_strncpyz(qm.name,"camp1",sizeof qm.name);
    Q_strncpyz(qm.address,"127.0.0.1:29070",sizeof qm.address);
    qm.slotMode=qm.live?qm.activeMode==Q1_COOP:1;
    qScan(); qSlots();
    qm.tab=qm.live?QP_SQUAD:QP_PLAY;
    qm.open=1;
    trap->Key_SetCatcher(KEYCATCH_UI);
    trap->Print(va("Q1 library %d profiles, %d local maps\n",qm.ngroup,qm.nmap));
}
static qmenuRow_t *qRow(int type,const char *label,const char *value,const char *hint) {
    qmenuRow_t *r=&qm.rows[qm.num++];
    memset(r,0,sizeof *r);
    r->type=type;
    Q_strncpyz(r->title,label,sizeof r->title);
    Q_strncpyz(r->value,value,sizeof r->value);
    Q_strncpyz(r->hint,hint,sizeof r->hint);
    return r;
}
static void qCycle(const char *label,int *n,int low,int high,const char *value,const char *hint) {
    qmenuRow_t *r=qRow(QR_CYCLE,label,value?value:va("%d",*n),hint);
    r->number=n; r->low=low; r->high=high;
}
static void qOption(const char *label,int *n,const char *hint) {
    qCycle(label,n,0,1,*n?"On":"Off",hint);
}
static void qEdit(const char *label,char *s,int size,const char *hint) {
    qmenuRow_t *r=qRow(QR_TEXT,label,s==qm.password && s[0]?"********":s[0]?s:"Enter text",hint);
    r->edit=s; r->limit=size;
}
static void qAction(const char *label,int code,const char *text,const char *hint) {
    qRow(QR_ACT,label,text,hint)->code=code;
}
static void qSelect(void) {
    qmenuGroup_t *g=&qm.groups[qm.group];
    qmenuMap_t *m=&qm.maps[qm.map];
    if (!qm.nmap) {
        qAction("No maps installed",QA_RESCAN,"Scan again","Deploy map and media packages from MapForge into the local nicjk folder.");
        return;
    }
    qCycle("Edition and campaign",&qm.group,0,qm.ngroup-1,g->title,"Choose a local profile. Editions have independent programs, maps and music.");
    qCycle("Map",&qm.map,g->first,g->first+g->count-1,va("%s   /   %.3g x",m->map,m->scale),
           "Use the hub for a full campaign. Choose Practice to protect campaign saves.");
}
static void qRows(void) {
    qmenuMap_t *m=&qm.maps[qm.map];
    qmenuGroup_t *g=&qm.groups[qm.group];
    int count=qm.slotCount[qm.slotMode];
    qm.num=0;
    switch (qm.tab) {
    case QP_PLAY:
        qCycle("Session",&qm.session,0,ARRAY_LEN(qSessions)-1,qSessions[qm.session],"Companions use co-op rules. Practice cannot save over campaign progress.");
        qSelect();
        qCycle("Rules",&qm.rules,0,2,qRules[qm.rules],"Hybrid keeps the saber and Force with Quake movement.");
        qCycle("Difficulty",&qm.skill,0,3,qSkills[qm.skill],"The installed hub can override this setting. Follow the marked skill paths.");
        qAction("Party settings",QA_SWAP,va("%d seats   /   fill to %d",qm.seats,qm.fill),"Change slots, companion behavior, access and exit policy.");
        if (qm.nmap) qAction(qm.session==3?"Start practice":qm.session>=4?"Start match":"New game",QA_START,m->alias,"Launch on this PC. Select the same edition on each friend's PC.");
        qAction("Continue",QA_CONTINUE,qm.session==0?"Last solo save":"Last co-op save","Validate and restore the local host's last shutdown or empty-server save.");
        break;
    case QP_HOST:
        qCycle("Party size",&qm.seats,1,Q1_SEATS-1,NULL,"Four is the starting preset. Capacity above tested map limits is experimental.");
        qCycle("Reserved human seats",&qm.reserve,0,qm.seats,NULL,"Companions leave this many places free for people.");
        qCycle("Fill party to",&qm.fill,0,qm.seats,qm.fill?NULL:"Humans only","Set the target party size including players. Choose zero to disable fill.");
        qCycle("Companions",&qm.fixed,0,1,qm.fixed?"Fixed":"Replaceable","A new player can take a replaceable companion's place without a second spawn.");
        qOption("Bot takeover",&qm.takeover,"An absent member's existing pawn can be controlled by a bot.");
        qOption("Allow new members",&qm.join,"When off, the operator assigns returning players using their saved member IDs.");
        qCycle("Exit policy",&qm.exit,0,3,qExit[qm.exit],"Only people can request a campaign transition.");
        qOption("Friendly fire",&qm.ff,"Turn off for assisted co-op. Hazards and map damage remain active.");
        qOption("Player collision",&qm.block,"Allow teammates to pass through each other in narrow corridors when off.");
        qEdit("Server password",qm.password,sizeof qm.password,"Optional. Use letters, digits, hyphens or underscores. Never saved in a checkpoint.");
        qAction("Back to play",QA_BACK,"Choose campaign","Review selected session, rules and campaign.");
        break;
    case QP_JOIN:
        qEdit("Server address",qm.address,sizeof qm.address,"Enter the host name or address and port, then press Enter.");
        qEdit("Password",qm.password,sizeof qm.password,"Optional. Type the host's password. The characters stay hidden.");
        qAction("Join co-op",QA_CONNECT,"Connect","Supply your own local map and game bank. Private packs are never downloaded.");
        qAction("Server browser",QA_BROWSER,"Browse LAN and Internet","Look for Q1 in the map column. The server verifies your local profile on join.");
        qAction("Check local files",QA_REPORT,va("%d profile%s   /   %d map%s",qm.ngroup,qm.ngroup==1?"":"s",qm.nmap,qm.nmap==1?"":"s"),"Select Library to check the required campaign, edition and music.");
        break;
    case QP_SAVES:
        qCycle("Save directory",&qm.slotMode,0,1,qm.slotMode?"Co-op":"Solo","These checkpoints belong to this PC. Remote players cannot replace server state.");
        if (count) {
            const char *slot=qm.slots[qm.slotMode][qm.slot];
            if (qm.cacheSlot!=qm.slot || qm.cacheMode!=qm.slotMode) {
                qm.cacheSlot=qm.slot; qm.cacheMode=qm.slotMode;
                qm.valid=UIQ_Checkpoint(qm.home,slot,qm.slotMode,&qm.saved);
                qm.member=0;
                if (qm.valid && qm.slotMode) {
                    int i;
                    for (i=0;i<qm.saved.game.capacity;i++)
                        if (qm.saved.members[i].id && !qm.saved.members[i].companion) {
                            qm.member=qm.saved.members[i].id;
                            break;
                        }
                }
            }
            qCycle("Checkpoint",&qm.slot,0,count-1,slot,"Check the map, rules, member and bot target before continuing.");
            qRow(QR_INFO,"World",qm.valid?va("%s  /  %s",qm.saved.alias,qRules[qm.saved.game.rules]):"Unreadable save","Damaged or incompatible files are rejected before launch.");
            if (qm.valid && qm.slotMode) {
                qCycle("Host member ID",&qm.member,0,qm.saved.nextMember,qm.member?NULL:"Spectate","Choose a saved human member to reclaim on this PC, or spectate and assign manually.");
                qCycle("Fill party to",&qm.fill,0,qm.saved.game.capacity,qm.fill?NULL:"Humans only","Set the party target for this restart. Saved capacity still applies.");
            }
            qAction("Load checkpoint",QA_LOAD,qm.valid?"Continue":"Unavailable","Load exactly this save. Returning friends can be assigned from the Squad tab.");
        } else qRow(QR_INFO,"Checkpoints","No local saves","Start a campaign and use a named save, quicksave or shutdown save.");
        if (qm.host) {
            qEdit("Save name",qm.name,sizeof qm.name,"Letters, digits, underscores or hyphens. Enter to finish editing.");
            qAction("Save now",QA_SAVE,"Write checkpoint","Campaign sessions only. The previous good file is kept as a backup.");
            qAction("Restart level",QA_RESTART,"Restore level start","Restores the last level-start save on this host.");
        }
        qAction("Refresh saves",QA_REFRESH,"Read local files","Scan the host's checkpoint store again.");
        break;
    case QP_SQUAD:
        if (!qm.live) {
            qRow(QR_INFO,"No active party","Start or join a game","Open this page again during a campaign.");
            qAction("Back to play",QA_BACK,"Choose campaign","Start a local campaign.");
            break;
        }
        qAction("Party roster",QA_PARTY,qm.active,"Print membership, health, ammunition and the current order in the console.");
        qCycle("Companion",&qm.target,0,32,qm.target?va("Member %d",qm.target):"Whole squad","Choose the persistent member ID shown in the party roster.");
        qCycle("Order",&qm.order,0,ARRAY_LEN(qOrders)-1,qOrders[qm.order],"Aim at an enemy, control, item or location before opening this menu.");
        qAction("Issue order",QA_ORDER,"Send","The server acknowledges valid orders. A new task replaces the old one.");
        qAction("Ready for exit",QA_READY,"Confirm","Confirm the pending party destination.");
        qAction("Cancel exit",QA_CANCEL,"Stay here","Dismiss the current request without changing levels.");
        if (qm.host) {
            qCycle("Joining client",&qm.client,0,MAX_CLIENTS-1,NULL,"Use the connection number shown by the server's status command.");
            qCycle("Saved member",&qm.claim,1,Q1_SEATS,NULL,"Choose a member ID that has no human controller.");
            qAction("Assign player",QA_CLAIM,"Reclaim pawn","Host only. Assign a synchronized spectator to an existing pawn.");
        }
        qAction("Path diagnostics",QA_NAV,"Show in console","Report active navigation, path searches and peak time.");
        break;
    case QP_SETTINGS:
        qCycle("Music volume",&qm.music,0,10,va("%d %%",qm.music*10),"Your local soundtrack level. Missing music never blocks joining.");
        qCycle("Effects volume",&qm.sound,0,10,va("%d %%",qm.sound*10),"Your local NicJK sound effects level.");
        qOption("Third person",&qm.third,"Use the standard NicJK third-person camera where supported.");
        qOption("Diagnostics",&qm.overlay,"Show the local campaign diagnostics overlay.");
        qOption("Pause when empty",&qm.pause,"Pause co-op after the last person leaves. The host writes a shutdown save.");
        qAction("Back to play",QA_BACK,"Choose campaign","Configure a party or continue from a save.");
        break;
    case QP_LIBRARY:
        qSelect();
        if (qm.nmap) {
            qRow(QR_INFO,"Package",m->alias,"Private files stay on this PC.");
            qRow(QR_INFO,"Campaign logic",!m->logic?"No local program":!g->media?"Missing media bank":"Local program and bank","Use MapForge to build the matching game bank and private maps.");
            qRow(QR_INFO,"Installed maps",va("%d",g->count),"This is the count in this profile, including different scales.");
            qRow(QR_INFO,"Local soundtrack",g->music?va("%d tracks",g->music):"Not installed","Music is optional. Build the private audio cache on every participating PC.");
            qRow(QR_INFO,"Gameplay ID",va("%.24s",m->hash),"Join checks use the entire manifest. Cosmetic changes can keep this ID.");
        }
        qAction("Rescan",QA_RESCAN,"Read installed profiles","Restart NicJK after deploying new PK3 files.");
        qAction("Back to play",QA_BACK,"Choose campaign","Launch the selected map.");
        break;
    }
    if (qm.sel<0 || qm.sel>=qm.num) qm.sel=0;
}
static void qGo(int tab) {
    qm.tab=tab; qm.sel=qm.confirm=qm.editing=0; qm.note[0]=0;
}
static void qMessage(const char *msg) {
    Q_strncpyz(qm.note,msg,sizeof qm.note);
    trap->Print("Q1 menu %s\n",qm.note);
}
static void qClose(void) {
    qm.open=qm.editing=0;
    memset(qm.password,0,sizeof qm.password);
    if (!Menu_GetFocused() || qm.live) UI_SetActiveMenu(UIMENU_NONE);
}
static void qSend(const char *cmd) {
    char text[256];
    Com_sprintf(text,sizeof text,"%s\n",cmd);
    qClose();
    trap->Cmd_ExecuteText(EXEC_APPEND,text);
}
static void qSet(const char *name,int v) { trap->Cvar_Set(name,va("%d",v)); }
static const char *qBaseSettings[]={"g_gametype","sv_maxclients","bot_enable","bot_minplayers",
    "g_inactivity","sv_allowDownload","sv_httpDownloads","sv_pure","timelimit","fraglimit","duel_fraglimit",
    "g_quakeSession","g_quakeRules","g_quakePractice","g_quakeSeats","g_quakeFill","g_quakeReserve",
    "g_quakeSkill","g_quakeConfirm","g_quakeFixedBots","g_quakeJoin","g_quakeTakeover","g_quakePauseEmpty",
    "g_quakeExitPolicy","g_quakeFriendlyFire","g_quakeBlocking","g_quakeSaberOnly","g_quakeForcePreset",
    "g_forcePowerDisable","g_weaponDisable","g_forceBothSides","g_spawnInvulnerability","g_quakeSyncTimeout"};
static void qRestore(void) {
    char text[96];
    int i;
    if (!trap->Cvar_VariableValue("ui_q1Host") || trap->Cvar_VariableValue("sv_running")) return;
    for (i=0;i<ARRAY_LEN(qBaseSettings);i++) {
        trap->Cvar_VariableStringBuffer(va("ui_q1Old%d",i),text,sizeof text);
        trap->Cvar_Set(qBaseSettings[i],text);
    }
    // Never mirror a credential into another cvar.
    if (trap->Cvar_VariableValue("ui_q1Password")) trap->Cvar_Set("g_password","");
    qSet("ui_q1Password",0); qSet("ui_q1Host",0);
    trap->Cvar_Set("g_q1Bindings","");
    trap->Cvar_Set("g_q1Load","");
    qSet("g_q1HostMember",0);
}
static void qBackup(void) {
    int i;
    char text[96];
    if (trap->Cvar_VariableValue("ui_q1Host")) return;
    for (i=0;i<ARRAY_LEN(qBaseSettings);i++) {
        trap->Cvar_VariableStringBuffer(qBaseSettings[i],text,sizeof text);
        trap->Cvar_Set(va("ui_q1Old%d",i),text);
    }
    qSet("ui_q1Host",1);
}
static void qLaunch(const char *slot,int session) {
    int i,match=qm.map,rules=qm.rules,seats=qm.seats,member=0;
    int solo=session==0 || session==3;
    int coop=session==1 || session==2;
    qmenuMap_t *m;
    q1_party_t p;
    char oldPassword[128];
    if (slot) {
        if (!qValid(slot,33) || !UIQ_Checkpoint(qm.home,slot,coop?Q1_COOP:Q1_SOLO,&p)) {
            qMessage("No valid checkpoint. Choose a named save under Saves."); return;
        }
        for (match=0;match<qm.nmap;match++) if (!strcmp(p.alias,qm.maps[match].alias)) break;
        if (match>=qm.nmap || strcmp(p.campaign,qm.maps[match].campaign) || strcmp(p.game.manifest,qm.maps[match].hash)) {
            qMessage(va("Local content differs. Rebuild %s and its bank in MapForge.",p.alias)); return;
        }
        rules=p.game.rules; seats=p.game.capacity;
        if (coop) {
            for (i=0;i<seats;i++) {
                if (p.members[i].id && !p.members[i].companion &&
                    (p.members[i].id==qm.member || (!qm.member && qm.tab!=QP_SAVES))) {
                    member=p.members[i].id; break;
                }
            }
            if (qm.member && !member) { qMessage("Choose a saved human member, or select Spectate."); return; }
        }
    }
    if (match<0 || match>=qm.nmap) { qMessage("Install a local campaign from MapForge."); return; }
    m=&qm.maps[match];
    if (!m->logic || !qm.groups[m->groupId].media) {
        qMessage("This profile needs its own local game program and media bank."); return;
    }
    if (qm.live && !qm.host) { qMessage("Disconnect from the remote server before hosting."); return; }
    if (qm.live && slot && qm.activeMode==(coop?Q1_COOP:Q1_SOLO)) {
        qSend(va("cmd quake_load %s",slot)); return;
    }
    if (qm.live) { qMessage("Disconnect first. The host writes a recovery checkpoint on shutdown."); return; }
    trap->Cvar_VariableStringBuffer("g_password",oldPassword,sizeof oldPassword);
    if (*qm.password && *oldPassword && strcmp(qm.password,oldPassword)) {
        qMessage("An existing host password is set. Clear this field to keep that password."); return;
    }
    if (solo) seats=1;
    qBackup();
    trap->Cvar_Set("g_quakeSession",qModes[session]);
    trap->Cvar_Set("g_quakeRules",qRuleIds[rules]);
    trap->Cvar_Set("g_q1Load",slot?slot:"");
    trap->Cvar_Set("g_q1Bindings","");
    qSet("g_q1HostMember",member);
    qSet("g_gametype",rules==Q1_CLASSIC && (solo || coop)?GT_SINGLE_PLAYER:GT_FFA);
    qSet("sv_maxclients",Com_Clampi(2,MAX_CLIENTS,seats+2));
    qSet("bot_enable",1); qSet("bot_minplayers",0);
    qSet("sv_allowDownload",0); qSet("sv_httpDownloads",0); qSet("sv_pure",0);
    if (solo || coop) { qSet("fraglimit",0); qSet("timelimit",0); qSet("duel_fraglimit",0); qSet("g_inactivity",0); }
    qSet("g_quakeSeats",seats); qSet("g_quakeReserve",solo?0:session==2?1:qm.reserve);
    qSet("g_quakeFill",solo?0:session==2?seats:qm.fill); qSet("g_quakeFixedBots",session==2 || qm.fixed);
    qSet("g_quakeSkill",qm.skill); qSet("g_quakePractice",session==3);
    qSet("g_quakeConfirm",!solo && qm.exit!=3); qSet("g_quakeExitPolicy",qm.exit%3);
    qSet("g_quakeJoin",session!=2 && qm.join); qSet("g_quakeTakeover",qm.takeover);
    qSet("g_quakePauseEmpty",qm.pause); qSet("g_quakeFriendlyFire",qm.ff); qSet("g_quakeBlocking",qm.block);
    qSet("g_quakeSaberOnly",1); qSet("g_quakeForcePreset",1); qSet("g_quakeSyncTimeout",120);
    if ((solo || coop) && rules!=Q1_CLASSIC) {
        qSet("g_forcePowerDisable",0); qSet("g_weaponDisable",0);
        qSet("g_forceBothSides",1); qSet("g_spawnInvulnerability",0);
    }
    if (qm.password[0] && !*oldPassword && !solo) {
        qSet("ui_q1Password",1);
        trap->Cvar_Set("g_password",qm.password);
    }
    qSend(va("map %s",m->alias));
}
static void qActionRun(int action) {
    switch (action) {
    case QA_START: qLaunch(NULL,qm.session); break;
    case QA_LOAD:
        if (!qm.valid) { qMessage("Select a checkpoint with an intact checksum."); break; }
        qLaunch(qm.slots[qm.slotMode][qm.slot],qm.slotMode); break;
    case QA_CONTINUE: qLaunch("continue",qm.session==0?0:1); break;
    case QA_SWAP: qGo(QP_HOST); break;
    case QA_CONNECT:
        if (!*qm.address || strspn(qm.address,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789[].:-_")!=strlen(qm.address)) {
            qMessage("Enter a server name or IP and optional port."); break;
        }
        if (*qm.password) trap->Cvar_Set("password",qm.password);
        qSend(va("connect %s",qm.address)); break;
    case QA_BROWSER:
        qClose();
        if (uiInfo.inGameLoad) UI_LoadNonIngame();
        trap->Key_SetCatcher(KEYCATCH_UI);
        Menus_ActivateByName("joinserver");
        break;
    case QA_SAVE:
        if (qValid(qm.name,33) && Q_stricmp(qm.name,"relay")) qSend(va("cmd quake_save %s",qm.name));
        else qMessage("Choose a name of 1 to 32 letters, digits, underscores or hyphens.");
        break;
    case QA_REFRESH: qSlots(); qMessage("Local checkpoint list refreshed."); break;
    case QA_RESTART: qSend("cmd quake_restart"); break;
    case QA_READY: qSend("cmd quake_ready"); break;
    case QA_CANCEL: qSend("cmd quake_cancel"); break;
    case QA_PARTY: qSend("cmd quake_party"); break;
    case QA_ORDER:
        if (qm.target) qSend(va("cmd quake_botOrder %s %d",qOrdersId[qm.order],qm.target));
        else qSend(va("cmd quake_botOrder %s all",qOrdersId[qm.order]));
        break;
    case QA_NAV: qSend("cmd quake_navReport"); break;
    case QA_REPORT: qGo(QP_LIBRARY); break;
    case QA_CLAIM: qSend(va("cmd quake_claim %d %d",qm.client,qm.claim)); break;
    case QA_RESCAN: qScan(); qMessage("Local library refreshed."); break;
    case QA_BACK: qGo(QP_PLAY); break;
    }
}
static void qChange(qmenuRow_t *row,int delta) {
    int *p=row->number,v;
    if (!p || row->high<row->low) return;
    v=*p+delta;
    *p=v<row->low?row->high:v>row->high?row->low:v;
    if (p==&qm.group) qm.map=qm.groups[qm.group].start;
    if (p==&qm.seats) {
        if (qm.reserve>qm.seats) qm.reserve=qm.seats;
        if (qm.fill>qm.seats) qm.fill=qm.seats;
    }
    if (p==&qm.slotMode) qm.slot=0;
    if (p==&qm.slotMode || p==&qm.slot) qm.member=0;
    if (p==&qm.music || p==&qm.sound) trap->Cvar_Set(p==&qm.music?"s_musicvolume":"s_volume",va("%.1f",*p*.1f));
    if (p==&qm.overlay) qSet("cg_q1Debug",qm.overlay);
    if (p==&qm.third) qSet("cg_thirdPerson",qm.third);
}
static int qEntry(void) {
    menuDef_t *menu=Menu_GetFocused();
    char check[240];
    if (!menu || !menu->window.name) return 0;
    if (!Q_stricmp(menu->window.name,"main")) return 1;
    return !Q_stricmp(menu->window.name,"ingame") && trap->GetConfigString(26,check,sizeof check)
        && !Q_stricmpn(check,"Q1V1 ",5)?2:0;
}
static int qInside(float x,float y,float w,float h) {
    return uiInfo.uiDC.cursorx>=x && uiInfo.uiDC.cursorx<x+w &&
        uiInfo.uiDC.cursory>=y && uiInfo.uiDC.cursory<y+h;
}
static int qHover(void) {
    int i;
    for (i=0;i<qm.num;i++) if (qInside(45,111+i*25,550,24)) return i;
    return -1;
}
static int qMouse(void) {
    int hot;
    if (!qm.open) return 0;
    hot=qHover();
    if (hot>=0 && !qm.editing && qm.sel!=hot) { qm.sel=hot; qm.confirm=0; qm.note[0]=0; }
    return 1;
}
static int qKey(int key,qboolean down) {
    qmenuRow_t *r;
    int i,hot;
    if (!qm.open) {
        if (down && (key==A_F6 || key==A_MOUSE1)) {
            int entry=qEntry();
            if (entry && (key==A_F6 || qInside(18,entry==2?42:437,148,29))) {
                qOpen(); return 1;
            }
        }
        return 0;
    }
    if (!down) return 1;
    qRows();
    r=&qm.rows[qm.sel];
    if (qm.editing && r->edit) {
        int n=(int)strlen(r->edit);
        if (key==A_ENTER || key==A_KP_ENTER || key==A_ESCAPE || key==A_MOUSE2 || key==A_TAB) {
            qm.editing=0; return 1;
        }
        if (key==A_BACKSPACE && n) { r->edit[n-1]=0; return 1; }
        if (key==A_DELETE) { r->edit[0]=0; return 1; }
        if ((key&K_CHAR_FLAG) && n+1<r->limit) {
            int c=key&~K_CHAR_FLAG;
            if (c>32 && c<127 && (strchr(qNames,c) || (r->edit==qm.address && strchr("[].:",c)))) {
                r->edit[n]=(char)c; r->edit[n+1]=0;
            }
        }
        if (key!=A_MOUSE1) return 1;
        qm.editing=0;
    }
    if (key&K_CHAR_FLAG) return 1;
    if (key==A_ESCAPE || key==A_F6) { qClose(); return 1; }
    if (key==A_TAB) { qGo((qm.tab+1)%ARRAY_LEN(qTabs)); return 1; }
    if (key>=A_F1 && key<=A_F5) { qGo(key-A_F1); return 1; }
    if (key==A_CURSOR_UP || key==A_CURSOR_DOWN || key==A_MWHEELUP || key==A_MWHEELDOWN) {
        qm.sel=(qm.sel+qm.num+((key==A_CURSOR_UP || key==A_MWHEELUP)?-1:1))%qm.num;
        qm.confirm=0; qm.note[0]=0;
        return 1;
    }
    if (key==A_MOUSE1 || key==A_MOUSE2) {
        if (qInside(523,40,72,26)) { qClose(); return 1; }
        for (i=0;i<ARRAY_LEN(qTabs);i++) if (qInside(45+i*79,73,78,26)) { qGo(i); return 1; }
        hot=qHover();
        if (hot<0) return 1;
        qm.sel=hot; r=&qm.rows[hot];
    }
    if (key!=A_CURSOR_LEFT && key!=A_CURSOR_RIGHT && key!=A_ENTER && key!=A_KP_ENTER && key!=A_MOUSE1 && key!=A_MOUSE2) return 1;
    qm.note[0]=0;
    if (r->type==QR_CYCLE) {
        qChange(r,(key==A_MOUSE2 || key==A_CURSOR_LEFT || (key==A_MOUSE1 && qInside(249,110,40,275)))?-1:1);
    } else if (key==A_ENTER || key==A_KP_ENTER || key==A_MOUSE1) {
        if (r->type==QR_TEXT) qm.editing=1;
        else if (r->type==QR_ACT) {
            if ((r->code==QA_RESTART || r->code==QA_LOAD || r->code==QA_CLAIM || r->code==QA_SAVE) && qm.confirm!=qm.sel+1) {
                qm.confirm=qm.sel+1;
                qMessage("Press Enter or click the selected action again to confirm.");
                return 1;
            }
            qm.confirm=0;
            qActionRun(r->code);
        }
    }
    return 1;
}
static vec4_t qDark={.031f,.050f,.078f,.985f},qPanel={.061f,.09f,.133f,1},qBlue={.1f,.165f,.215f,1},
    qFocus={.135f,.218f,.28f,1},qGold={1,.72f,.345f,1},qLight={.955f,.97f,.99f,1},qDim={.67f,.77f,.84f,1},
    qShade={.009f,.014f,.02f,.79f};
static void qText(int x,int y,int width,float scale,vec4_t color,const char *label) {
    if (!label || !*label) return;
    if (width>0) {
        float len=(float)Text_Width(label,scale,2);
        if (len>width) scale*=width/len;
    }
    Text_Paint(x,y,scale,color,label,0,0,ITEM_TEXTSTYLE_NORMAL,2);
}
static void qDraw(void) {
    int i,entry;
    if (!(trap->Key_GetCatcher()&KEYCATCH_UI)) return;
    if (!qm.open) {
        entry=qEntry();
        if (entry) {
            int y=entry==2?42:437;
            int hot=qInside(18,y,148,29);
            if (entry==1) qRestore();
            UI_FillRect(18,y,148,29,hot?qFocus:qDark);
            UI_FillRect(18,y,2,29,qGold);
            qText(28,y+6,110,.64f,hot?qGold:qLight,entry==2?"Quake party":"Quake campaigns");
            qText(141,y+7,18,.53f,qGold,"F6");
        }
        return;
    }
    qRows();
    UI_FillRect(0,0,640,480,qShade);
    UI_FillRect(30,24,580,432,qDark);
    UI_FillRect(30,24,580,2,qGold);
    qText(45,34,194,.96f,qLight,"Quake campaigns");
    qText(250,42,255,.55f,qDim,qm.live?qm.active:va("%d profile%s    /    %d local map%s",qm.ngroup,qm.ngroup==1?"":"s",qm.nmap,qm.nmap==1?"":"s"));
    qText(541,42,54,.59f,qInside(523,40,72,26)?qGold:qDim,"Esc   Close");
    for (i=0;i<ARRAY_LEN(qTabs);i++) {
        int x=45+i*79;
        int hot=qInside(x,73,78,26);
        UI_FillRect(x,73,77,26,qm.tab==i?qBlue:hot?qFocus:qPanel);
        if (qm.tab==i) UI_FillRect(x,97,77,2,qGold);
        qText(x+10,77,60,.66f,qm.tab==i?qGold:hot?qLight:qDim,qTabs[i]);
    }
    for (i=0;i<qm.num;i++) {
        qmenuRow_t *r=&qm.rows[i];
        int y=111+i*25,hot=qm.sel==i;
        UI_FillRect(45,y,550,24,hot?qFocus:qPanel);
        if (hot) UI_FillRect(45,y,3,24,qGold);
        qText(56,y+4,187,.62f,hot?qLight:r->type==QR_ACT?qGold:qDim,r->title);
        qText(287,y+4,270,.62f,hot?qGold:qLight,r->value);
        if (r->type==QR_CYCLE) {
            qText(262,y+4,16,.65f,hot?qGold:qDim,"<");
            qText(574,y+4,16,.65f,hot?qGold:qDim,">");
        } else if (r->type==QR_ACT) qText(570,y+4,20,.59f,qGold,">>");
        else if (r->type==QR_TEXT && hot) qText(561,y+5,28,.53f,qGold,qm.editing?"OK":"Edit");
    }
    qText(46,393,548,.55f,qDim,qm.rows[qm.sel].hint);
    UI_FillRect(45,416,550,1,qBlue);
    qText(46,424,548,.56f,qm.note[0]?qGold:qDim,qm.note[0]?qm.note:qm.editing?
        "Type to edit     /     Delete clears     /     Enter finishes":
        "Tab   Change page       Up / Down   Select       Left / Right   Change       Enter   Choose");
}
static int qNumber(const char *s,int low,int high,int *out) {
    long v;
    if (!*s) return 1;
    if (strspn(s,"0123456789")!=strlen(s) || strlen(s)>9) return 0;
    v=strtol(s,NULL,10);
    if (v<low || v>high) return 0;
    *out=(int)v;
    return 1;
}

/* Once a server is running its game code owns these commands and checks
 * the caller's authority. These forms work from a disconnected main menu. */
static int qOfflineCommand(const char *cmd) {
    int i,match=-1;
    int solo=!Q_stricmp(cmd,"quake_newGame");
    int coop=!Q_stricmp(cmd,"quake_hostCoop");
    int practice=!Q_stricmp(cmd,"quake_loadMap");
    int resume=!Q_stricmp(cmd,"quake_resumeCoop");
    int restore=resume || !Q_stricmp(cmd,"quake_continue");
    char a[70],b[32],c[24],d[24],e[24];
    uiClientState_t state;
    if (!solo && !coop && !practice && !restore) return 0;
    trap->GetClientState(&state);
    if (state.connState!=CA_DISCONNECTED || trap->Cvar_VariableValue("sv_running")) return 0;
    trap->Cmd_Argv(1,a,sizeof a); trap->Cmd_Argv(2,b,sizeof b);
    trap->Cmd_Argv(3,c,sizeof c); trap->Cmd_Argv(4,d,sizeof d); trap->Cmd_Argv(5,e,sizeof e);
    qOpen();
    if (restore) {
        if (*c || (*b && (!resume || !qNumber(b,0,999999999,&qm.member)))) {
            qMessage("Use quake_continue [slot] or quake_resumeCoop [slot] [member ID].");
            return 1;
        }
        qLaunch(*a?a:"continue",resume?1:0);
        return 1;
    }
    if (!*a && !practice && qm.ngroup) match=qm.group;
    for (i=0;i<qm.ngroup && !practice;i++) if (!Q_stricmp(a,qm.groups[i].id)) match=i;
    if (match>=0) {
        qm.group=match; qm.map=qm.groups[match].start;
        if (Q_stricmp(qm.maps[qm.map].map,"start") && Q_stricmp(qm.maps[qm.map].map,"hipstart")) {
            qMessage("Campaign entry missing. Install its hub or use quake_loadMap for practice.");
            return 1;
        }
    } else {
        for (i=0;i<qm.nmap;i++) if (!Q_stricmp(a,qm.maps[i].alias)) break;
        if (i==qm.nmap) {
            qMessage("No matching installation. Use quake_listCampaigns or quake_listMaps.");
            return 1;
        }
        qm.group=qm.maps[i].groupId; qm.map=i;
    }
    if (*c) {
        for (i=0;i<ARRAY_LEN(qRuleIds);i++) if (!Q_stricmp(c,qRuleIds[i])) break;
        if (i==ARRAY_LEN(qRuleIds)) { qMessage("Select ja, hybrid or classic."); return 1; }
        qm.rules=i;
    }
    if (!qNumber(b,0,3,&qm.skill) || (!coop && (*d || *e)) ||
        !qNumber(d,1,Q1_SEATS-1,&qm.seats) || !qNumber(e,0,qm.seats,&qm.fill) || trap->Cmd_Argc()>6) {
        qMessage("Use [campaign or map] [skill 0-3] [ja, hybrid or classic]. Co-op accepts [seats] [fill to].");
        return 1;
    }
    if (!*e) qm.fill=qm.seats;
    qLaunch(NULL,practice?3:coop?1:0);
    return 1;
}

#ifdef NICJK_Q1_TEST_DRIVER
/* Test build only. Exercise the normal UI callbacks in the private game
 * window. No system input, file-based commands or remote control. */
static int qTestPanel(void) {
    static const int keys[]={A_F6,A_ENTER,A_CURSOR_DOWN,A_CURSOR_UP,A_CURSOR_LEFT,A_CURSOR_RIGHT,A_TAB,A_ESCAPE};
    char a[20],b[20];
    int key=-1,x=-1,y=-1;
    uiClientState_t state;
    trap->GetClientState(&state);
    if (!trap->Cvar_VariableValue("ui_q1Test") || state.connState!=CA_DISCONNECTED) return 1;
    trap->Cmd_Argv(1,a,sizeof a); trap->Cmd_Argv(2,b,sizeof b);
    if (*b && qNumber(a,0,639,&x) && qNumber(b,0,479,&y) && x>=0 && y>=0) {
        uiInfo.uiDC.cursorx=x; uiInfo.uiDC.cursory=y;
        qMouse(); qKey(A_MOUSE1,qtrue);
    } else if (*a && !*b && qNumber(a,0,ARRAY_LEN(keys)-1,&key)) {
        qKey(keys[key],qtrue);
    } else return 1;
    trap->Print("Q1 UI test open=%d tab=%d row=%d session=%d rules=%d seats=%d fill=%d\n",
        qm.open,qm.tab,qm.sel,qm.session,qm.rules,qm.seats,qm.fill);
    return 1;
}
#endif
int UIQ_Command(const char *cmd) {
    int i;
#ifdef NICJK_Q1_TEST_DRIVER
    if (!Q_stricmp(cmd,"q1paneltest")) return qTestPanel();
#endif
    if (qOfflineCommand(cmd)) return 1;
    if (!Q_stricmp(cmd,"quake_menu")) { qOpen(); return 1; }
    if (!Q_stricmp(cmd,"quake_listCampaigns") || !Q_stricmp(cmd,"quake_listMaps")) {
        char filter[24]={0};
        int campaigns=!Q_stricmp(cmd,"quake_listCampaigns");
        trap->Cmd_Argv(1,filter,sizeof filter);
        qScan();
        if (campaigns) {
            for (i=0;i<qm.ngroup;i++) trap->Print("Q1 %s %s  %d maps  %d tracks  %s\n",qm.groups[i].id,
                qm.groups[i].title,qm.groups[i].count,qm.groups[i].music,qm.groups[i].media?"bank present":"missing bank");
        } else for (i=0;i<qm.nmap;i++) if (!filter[0] || !Q_stricmp(filter,qm.maps[i].group))
            trap->Print("Q1 %s  %s  scale %.3g  %s\n",qm.maps[i].alias,qm.maps[i].group,
                qm.maps[i].scale,qm.maps[i].logic?"program":"no program");
        return 1;
    }
    return 0;
}

