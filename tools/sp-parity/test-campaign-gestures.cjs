// node test-campaign-gestures.cjs <codemp/game folder> <new.cpp>
// Compile and run with assertions enabled.
'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const [root,out]=process.argv.slice(2);
const read=n=>fs.readFileSync(path.join(root,n+'.c'),'latin1').replaceAll('\r','');
const cb=read('g_ICARUScb'),cam=read('g_camera');
function fn(text,name){
 const i=text.indexOf(name+'( '),start=text.lastIndexOf('\n',i)+1,end=text.indexOf('\n}',i);
 assert(i>=0&&end>start,'missing '+name);return text.slice(start,end+2);
}
const code=`
#include <cassert>
#include <cstdlib>
#include <initializer_list>
#include <cstring>
typedef bool qboolean;
enum {GT_SINGLE_PLAYER=2, ET_NPC=3, MAX_ANIMATIONS=6, MAX_ANIM_FILES=4, MAX_GENTITIES=2,
 BOTH_STAND1_TALK1=1, BOTH_TALK1=2, TID_ANIM_LOWER=0,TID_ANIM_UPPER,TID_ANIM_BOTH,TID_CHAN_VOICE};
#define ARRAY_LEN(x) (sizeof(x)/sizeof(x[0]))
#define Q_stricmpn strncmp
#define Q_stricmp strcmp
#define G_DebugPrint(...) ((void)0)
const bool qtrue=true,qfalse=false;
struct {int gametype,time;} level;
struct animation_t {int numFrames,frameLerp;};
struct animTable_t {animation_t *anims;} bgAllAnims[MAX_ANIM_FILES];
struct Client {struct {int legsTimer,torsoTimer,legsAnim,torsoAnim;}ps;};
struct gentity_t {struct {int number,eType;}s; Client*client;int localAnimIndex,taskID[4];};
typedef gentity_t sharedEntity_t;
gentity_t g_entities[MAX_GENTITIES];int icarusVoiceDoneTime[MAX_GENTITIES];
int animTable,selected,complete[4],ticks,seen; bool academy,allowed,accept;
bool G_CampaignIsAcademy(){return academy;}
bool G_CampaignIsOutcast(){return !academy;}
bool G_CampaignScriptFrame(){return allowed;}
int GetIDForString(int,const char*){return selected;}
bool BG_HasAnimation(int,int a){return a>0&&a<MAX_ANIMATIONS;}
void SetUpperAnim(int i,int a){if(accept)g_entities[i].client->ps.torsoAnim=a;}
void SetLowerAnim(int i,int a){if(accept)g_entities[i].client->ps.legsAnim=a;}
void Q3_TaskIDClear(int *p){*p=-1;}
struct Trap {
 bool ICARUS_TaskIDPending(gentity_t *e,int n){return e->taskID[n]>=0;}
 void ICARUS_TaskIDComplete(gentity_t *e,int n){assert(ICARUS_TaskIDPending(e,n));++complete[n];Q3_TaskIDClear(&e->taskID[n]);}
 void ICARUS_MaintainTaskManager(int){++ticks;seen=complete[TID_ANIM_BOTH];}
} api,*trap=&api;
${fn(cb,'Q3_CampaignAnim')}
${fn(cb,'Q3_SetAnimUpper')}
${fn(cb,'Q3_SetAnimLower')}
${fn(cb,'G_ICARUS_CheckTasksCompleted')}
${fn(cam,'G_MaintainIcarus')}
int main(){
 animation_t anim[6]={{0,0},{30,50},{3,-80},{1,90},{5,20}};
 animation_t other[6]={{0,0},{14,35}};
 bgAllAnims[0].anims=anim;bgAllAnims[1].anims=other;
 Client cl={};auto &e=g_entities[1];e.s={1,ET_NPC};e.client=&cl;
 level.gametype=GT_SINGLE_PLAYER;academy=allowed=accept=true;
 selected=1;int d=0;
 assert(Q3_SetAnimUpper(1,"talk")&&cl.ps.torsoTimer==1450&&!cl.ps.legsTimer);
 assert(Q3_SetAnimLower(1,"talk")&&cl.ps.legsTimer==1450);
 e.localAnimIndex=1;Q3_SetAnimLower(1,"other");assert(cl.ps.legsTimer==455);
 e.localAnimIndex=0;selected=2;Q3_SetAnimLower(1,"reverse");assert(cl.ps.legsTimer==160);
 accept=false;selected=4;Q3_SetAnimUpper(1,"rejected");assert(cl.ps.torsoTimer==1450);
 for(int a:{-1,0,3,6}){selected=a;assert(Q3_CampaignAnim(1,"test",&d)==a&&!d);}
 selected=1;for(int idx:{-1,2,4}){e.localAnimIndex=idx;Q3_CampaignAnim(1,"test",&d);assert(!d);}
 e.localAnimIndex=0;e.client=nullptr;Q3_CampaignAnim(1,"test",&d);assert(!d);e.client=&cl;
 level.gametype=0;Q3_CampaignAnim(1,"test",&d);assert(!d);level.gametype=GT_SINGLE_PLAYER;
 academy=false;Q3_CampaignAnim(1,"test",&d);assert(!d);
 selected=-1;assert(Q3_CampaignAnim(1,"BOTH_TALKGESTURE1",&d)==BOTH_TALK1&&d==3000);
 // A split hold must wait until both tracks expire. Observe completion
 // in the same script tick, exactly once, even with repeated maintenance.
 e.taskID[0]=e.taskID[1]=e.taskID[2]=0;e.taskID[3]=-1;cl.ps.legsTimer=0;cl.ps.torsoTimer=50;
 G_MaintainIcarus(1);assert(e.taskID[0]==0&&ticks==1);
 academy=true;allowed=false;G_MaintainIcarus(1);assert(e.taskID[0]==0&&ticks==1);
 allowed=true;e.s.eType=0;G_MaintainIcarus(1);assert(e.taskID[0]==0&&ticks==2);
 e.s.eType=ET_NPC;G_MaintainIcarus(1);assert(e.taskID[0]==-1&&e.taskID[1]==0&&!seen);
 cl.ps.torsoTimer=0;G_MaintainIcarus(1);assert(seen==1&&!complete[0]&&!complete[1]);
 G_MaintainIcarus(1);assert(seen==1);
 e.taskID[0]=42;G_MaintainIcarus(1);assert(complete[0]==1);
}
`;
fs.writeFileSync(out,code,{flag:'wx'});
