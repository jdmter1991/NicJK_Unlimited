// node test-campaign-corners.cjs <NPC_move.c> <fresh.cpp>
'use strict';
const fs=require('node:fs'),assert=require('node:assert/strict');
const [file,out]=process.argv.slice(2),src=fs.readFileSync(file,'latin1').replaceAll('\r','');
const start=src.indexOf('static float NPC_CornerRadius('),b=src.indexOf('static qboolean NPC_AcademyPathLeg('),end=src.indexOf('\n}',b);
assert(start>0&&b>start&&end>b);
assert(src.includes('scale * NPC_CampaignGoalSpeed('));
assert(src.includes('NPC_SteerCinematicPoint( NPCS.NPC, &NPCS.ucmd, dir, pathScale )'));
const text=`#include <cassert>
#include <cmath>
#include <cstring>
using qboolean=int;
using vec3_t=float[3];
enum{qfalse,qtrue,MAX_GENTITIES=32,CONTENTS_BODY=2,CONTENTS_BOTCLIP=4,NIF_MACRO_NAV=16,WAYPOINT_NONE=-1};
struct trace_t{};
struct gentity_t;
struct gNPC_t{gentity_t*goalEntity;};
struct gentity_t{gNPC_t *NPC;struct{int number;}s;struct{vec3_t currentOrigin,maxs;}r;int waypoint,noWaypointTime,clipmask;};
struct navInfo_t{float distance;vec3_t direction,pathDirection;int flags;};
static struct{int time;}level;
static bool clear=true,avoid=true;
static void VectorCopy(const float*a,float*b){memcpy(b,a,sizeof(vec3_t));}
static bool VectorCompare(const float*a,const float*b){return !memcmp(a,b,sizeof(vec3_t));}
static void VectorSubtract(const float*a,const float*b,float*c){for(int i=0;i<3;i++)c[i]=a[i]-b[i];}
static float DotProduct(const float*a,const float*b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];}
static float VectorNormalize(float*a){float d=sqrtf(DotProduct(a,a));if(d)for(int i=0;i<3;i++)a[i]/=d;return d;}
static float DistanceSquared(const float*a,const float*b){vec3_t v;VectorSubtract(a,b,v);return DotProduct(v,v);}
static bool NAV_CheckAhead(gentity_t*,const float*,trace_t*,int mask){assert(mask==5);return clear;}
static bool NAVNEW_AvoidCollision(gentity_t*,gentity_t*,navInfo_t*,int,int){return avoid;}
static bool offsetTurn=false;
struct navapi{
 int Nav_GetNumNodes(){return 4;}
 void Nav_GetNodePosition(int n,float*p){const vec3_t nodes[4]={{0,0,0},{0,400,0},{300,400,0},{300,1000,0}};assert(n>=0&&n<4);VectorCopy(nodes[n],p);if(offsetTurn&&n==3){p[0]=355;p[1]=500;}}
 int Nav_GetNodeRadius(int n){return 150;}
 int Nav_GetBestNodeAltRoute2(int n,int end,int rejected){assert(rejected==-1&&end==3);return n+1;}
}api;
static navapi *trap=&api;
${src.slice(start,end+2)}
int main(){
 vec3_t a={200,0,0},b={};
 int checks=0;
 for(int i=-180;i<=180;i++)for(int n=0;n<3;n++)for(int r=20;r<=200;r+=20){
  float len=n==0?20.f:n==1?100.f:200.f;
  float angle=float(i*3.14159265359/180.0);
  b[0]=len*cosf(angle);b[1]=len*sinf(angle);
  if(fabsf(cosf(angle)-.5f)<.00001f)continue;
  const bool sharp=len>30&&(cosf(angle)<.5f||(len>150&&cosf(angle)<.64f));
  assert(NPC_CornerRadius(a,b,float(r))==(sharp?fmaxf(40.f,float(r)):0.f));++checks;
 }
 assert(checks>10000);
 gentity_t actor={},goal={};gNPC_t npc={&goal};actor.NPC=&npc;actor.r.maxs[0]=16;
 actor.waypoint=1;actor.noWaypointTime=2000;actor.clipmask=3;
 goal.waypoint=3;goal.r.currentOrigin[0]=300;goal.r.currentOrigin[1]=1000;
 navInfo_t info={};info.distance=1200;
 float speed=1;
 level.time=1000;assert(NPC_AcademyPathLeg(&actor,&info,&speed)&&speed==1&&info.direction[1]>.99f);
 actor.waypoint=-1;goal.waypoint=-1;level.time+=100;actor.r.currentOrigin[1]=325;
 assert(NPC_AcademyPathLeg(&actor,&info,&speed)&&speed==.5f);
 // On a cache refresh the MP nearest node can jump ahead while the
 // actor still needs to brake for the preceding corner.
 actor.waypoint=2;goal.waypoint=3;level.time+=100;speed=1;
 assert(NPC_AcademyPathLeg(&actor,&info,&speed)&&speed==.5f&&info.direction[1]>.99f);
 actor.waypoint=-1;goal.waypoint=-1;
 level.time+=100;actor.r.currentOrigin[1]=360;speed=1;offsetTurn=true;
 assert(NPC_AcademyPathLeg(&actor,&info,&speed)&&speed==1&&info.direction[0]>.98f);
 // Geometry yields dot 0.48 from node 1 but 0.59 from an
 // actor that left it 40 units early. The second corner must brake.
 level.time+=100;actor.r.currentOrigin[0]=225;actor.r.currentOrigin[1]=400;
 assert(NPC_AcademyPathLeg(&actor,&info,&speed)&&speed==.5f);
 actor.r.currentOrigin[0]=0;actor.r.currentOrigin[1]=360;offsetTurn=false;
 level.time+=100;clear=false;assert(!NPC_AcademyPathLeg(&actor,&info,&speed));
 clear=true;level.time+=100;assert(!NPC_AcademyPathLeg(&actor,&info,&speed));
 actor.waypoint=1;goal.waypoint=3;avoid=false;assert(!NPC_AcademyPathLeg(&actor,&info,&speed));
 avoid=true;assert(NPC_AcademyPathLeg(&actor,&info,&speed));
 goal.r.currentOrigin[0]=301;goal.waypoint=-1;level.time+=100;
 assert(!NPC_AcademyPathLeg(&actor,&info,&speed));
 goal.waypoint=3;assert(NPC_AcademyPathLeg(&actor,&info,&speed));
 level.time+=201;actor.waypoint=-1;assert(!NPC_AcademyPathLeg(&actor,&info,&speed));
}
`;
fs.writeFileSync(out,text,{flag:'wx'});
