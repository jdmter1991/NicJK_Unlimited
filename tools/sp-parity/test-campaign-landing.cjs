// Compile the real landing branch with the campaign's own goal test.
'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const [game,out]=process.argv.slice(2);
const read=f=>fs.readFileSync(path.join(game,f),'latin1').replaceAll('\r','');
const jump=read('NPC_behavior.c'),goal=read('NPC_goal.c');
function body(s,decl,finish){
 const i=s.indexOf(decl),j=s.indexOf(finish,i+decl.length);assert(i>0&&j>i);
 return s.slice(i,j).replace(/\/\*[\s\S]*?\*\//g,'');
}
const check=body(goal,'qboolean ReachedGoal( gentity_t *goal )','\n}')+'\n}';
const reached=body(goal,'void NPC_ReachedGoal( void )','\n}')+'\n}';
const landing=body(jump.slice(jump.indexOf('void NPC_BSJump (void)')),'case JS_LANDING:','case JS_WAITING:');
const code=String.raw`
#include <cassert>
#include <cstdio>
using qboolean=int;using vec3_t=float[3];
enum {qtrue=1,qfalse=0,JS_LANDING=3,JS_WAITING=4,TID_MOVE_NAV=8,FL_NO_KNOCKBACK=16,FL_NAVGOAL=32,
 NPCAI_MOVING=64,NPCAI_TOUCHED_GOAL=128,NAVGOAL_USE_RADIUS=256,GT_SINGLE_PLAYER=5};
struct Client {struct {int legsTimer;} ps;} client;
struct gentity_t {bool inuse;int flags;Client *client;
 struct {vec3_t currentOrigin,mins,maxs,absmin,absmax;} r;
} npc,goal;
using sharedEntity_t=gentity_t;
struct Info {int jumpState,aiFlags,goalTime,goalRadius;gentity_t *goalEntity,*tempGoal;} info;
struct {gentity_t *NPC;Info *NPCInfo;struct {int forwardmove;} ucmd;} NPCS;
struct {int gametype,time;} level;
bool g_inCamera,academy,pending;
int completes;
bool G_CampaignIsAcademy(){return academy;}
float DistanceSquared(const float*a,const float*b){float d=0;for(int i=0;i<3;i++)d+=(a[i]-b[i])*(a[i]-b[i]);return d;}
bool FlyingCreature(gentity_t*){return false;}
bool NAV_HitNavGoal(const float*,const float*,const float*,const float*,int,bool){return false;}
struct Imports{
 bool ICARUS_TaskIDPending(sharedEntity_t*,int tid){assert(tid==TID_MOVE_NAV);return pending;}
 void ICARUS_TaskIDComplete(sharedEntity_t*,int tid){assert(tid==TID_MOVE_NAV);completes++;pending=false;}
} imports,*trap=&imports;
void NPC_ClearGoal(){info.goalEntity=nullptr;}
`;
const tests=String.raw`
void place(float x,float y,float z){
 float a[]={x,y,z};for(int i=0;i<3;i++){
  npc.r.currentOrigin[i]=a[i];npc.r.absmin[i]=a[i]-(i==2?24.f:15.f);npc.r.absmax[i]=a[i]+(i==2?40.f:15.f);
 }
}
void reset(){
 client.ps.legsTimer=0;npc.client=&client;npc.flags=FL_NO_KNOCKBACK;
 level={GT_SINGLE_PLAYER,93000};goal.inuse=true;goal.flags=FL_NAVGOAL;
 goal.r.currentOrigin[0]=1567;goal.r.currentOrigin[1]=962;goal.r.currentOrigin[2]=536.125f;
 NPCS={&npc,&info,{57}};info={JS_LANDING,NPCAI_MOVING,0,12,&goal,&goal};
 academy=pending=g_inCamera=true;completes=0;place(1536.935f,961.042f,478.125f);
}
void done(){
 assert(info.jumpState==JS_WAITING&&!pending&&completes==1&&!info.goalEntity&&info.goalTime==level.time);
 assert(!NPCS.ucmd.forwardmove&&!(info.aiFlags&NPCAI_MOVING)&&!(npc.flags&FL_NO_KNOCKBACK));
}
int main(){
 reset();client.ps.legsTimer=1;land();assert(info.jumpState==JS_LANDING&&pending&&!completes);
 client.ps.legsTimer=0;land();assert(info.jumpState==JS_WAITING&&pending&&!completes&&info.goalEntity==&goal);
 assert(NPCS.ucmd.forwardmove&&info.aiFlags&NPCAI_MOVING&&npc.flags&FL_NO_KNOCKBACK);
 info.jumpState=JS_LANDING;place(1554.628f,962.548f,520.125f);land();done();
 reset();info.aiFlags|=NPCAI_TOUCHED_GOAL;land();done();
 reset();goal.inuse=false;land();done();
 reset();pending=false;land();done();
 reset();academy=false;land();done();
 reset();academy=false;level.gametype=0;land();done();
 puts("Intermediate ledge, reached, interrupted and non-Academy landings passed");
}
`;
fs.writeFileSync(out,[code,check,reached,'void land(){switch(info.jumpState){',landing,'default:break;}}',tests].join('\n'),{flag:'wx'});
