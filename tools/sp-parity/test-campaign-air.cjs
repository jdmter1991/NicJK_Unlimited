'use strict';
const fs=require('fs'),assert=require('node:assert/strict');
const [mp,sp,out]=process.argv.slice(2);
const read=f=>fs.readFileSync(f,'latin1').replaceAll('\r','');
const src=read(mp),ref=read(sp);
function take(s,pattern){
 const start=s.indexOf(pattern),end=s.indexOf('\n}',start);
 assert(start>0&&end>start,pattern);
 return s.slice(start,end+2);
}
const move=take(src,'static void PM_AirMove( void ) {');
assert(move.indexOf('commandSpeed = wishspeed;')>0&&move.indexOf('commandSpeed = wishspeed;')<move.indexOf('wishspeed *= scale;'));
assert(move.indexOf('PM_ScriptedAirControl( wishdir, commandSpeed )')>0);
const accel=take(src,'static void PM_Accelerate( vec3_t wishdir');
const base=take(ref,'static void PM_Accelerate( vec3_t wishdir').replace('PM_Accelerate','SP_Accelerate');
const statements=['pm_sp_airaccelerate','pm_sp_airDecelRate'].map(k=>src.match(new RegExp('const float\\s+'+k+'\\s*=.*?;'))[0]);
const code=`#include <cassert>
#include <cmath>
#include <cstdio>
#include <initializer_list>
using vec3_t=float[3];using qboolean=int;
enum {qtrue=1,qfalse=0,MAX_CLIENTS=32,MAX_GENTITIES=1024,PM_NORMAL=0,MV_SIEGE=1,GT_SINGLE_PLAYER=2,ET_NPC=3,CLASS_VEHICLE=4};
struct Entity {struct {int eType,NPC_class;} s;} g_entities[MAX_GENTITIES],*pm_entSelf;
struct State{int clientNum,pm_type,m_iVehicleNum;vec3_t velocity;} state;
struct Move{int gametype;State*ps;} obj={GT_SINGLE_PLAYER,&state},*pm=&obj;
struct Local{float frametime;}pml;
static int point,academy;
int G_CampaignIsAcademy(){return academy;}
int NPC_CinematicPointMove(Entity*e){assert(e==pm_entSelf);return point;}
int PM_GetMovePhysics(){return 0;}
float DotProduct(const float*a,const float*b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];}
void VectorScale(const float*a,float x,float*b){for(int i=0;i<3;i++)b[i]=a[i]*x;}
void VectorSubtract(const float*a,const float*b,float*c){for(int i=0;i<3;i++)c[i]=a[i]-b[i];}
float VectorNormalize(float*a){float n=sqrtf(DotProduct(a,a));if(n)VectorScale(a,1/n,a);return n;}
void VectorMA(const float*a,float x,const float*b,float*c){for(int i=0;i<3;i++)c[i]=a[i]+x*b[i];}
${statements.join('\n')}
${take(src,'static qboolean PM_CampaignWalker( void )\n{')}
${accel}
${base}
${take(src,'static qboolean PM_ScriptedAirControl(')}
int main(){
 int n=0;
 for(int mask=0;mask<128;mask++){
  point=mask&1;academy=mask&2;obj.gametype=mask&4?GT_SINGLE_PLAYER:0;
  state.clientNum=mask&8?65:0;state.pm_type=mask&16?PM_NORMAL:1;
  pm_entSelf=&g_entities[state.clientNum];pm_entSelf->s.eType=mask&32?ET_NPC:0;
  pm_entSelf->s.NPC_class=mask&64?0:CLASS_VEHICLE;
  for(float x:{-510.f,0.f,80.f,516.f})for(float y:{-134.f,0.f,270.f})
  for(float speed:{0.f,45.f,127.f,179.f})for(float dt:{.025f,.05f,.1f,.2f}){
   vec3_t dir={.968f,-.251f,0};VectorNormalize(dir);
   state.velocity[0]=x;state.velocity[1]=y;state.velocity[2]=-450;
   State before=state;pml.frametime=dt;
   int used=PM_ScriptedAirControl(dir,speed);assert(used==(mask==127));
   State result=state;state=before;
   if(used)SP_Accelerate(dir,speed*(DotProduct(state.velocity,dir)<0?1.35f:1.f),4.f);
   for(int i=0;i<3;i++)assert(fabsf(result.velocity[i]-state.velocity[i])<.0001f);
   n++;
  }
 }
 printf("Passed %d air steering and exclusion cases.\\n",n);
}`;
fs.writeFileSync(out,code,{flag:'wx'});
