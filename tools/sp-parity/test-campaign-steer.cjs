// Compare the real 3-D point steering routine with an independent vector calculation.
'use strict';
const fs=require('node:fs'),assert=require('node:assert/strict');
const [file,out]=process.argv.slice(2);
const src=fs.readFileSync(file,'latin1').replaceAll('\r','');
function body(name){
 const i=src.search(new RegExp('(?:static )?(?:void|float) '+name+'\\(')),j=src.indexOf('\n}',i);
 assert(i>0&&j>i,name);return src.slice(i,j+2);
}
const stub=[
'#include <cassert>','#include <cstdio>','#include <cmath>','#include <algorithm>','#include <initializer_list>',
'using vec3_t=float[3];using qboolean=bool;',
'enum {YAW=1,SCF_RUNNING=1,SCF_WALKING=2,NPCAI_WALKING=4,BUTTON_WALKING=8,NAVGOAL_USE_RADIUS=65536};',
'struct Pose{vec3_t currentAngles,currentOrigin;};',
'struct usercmd_t{int buttons,upmove,forwardmove,rightmove;};',
'struct Ent;struct AI{int desiredSpeed,scriptFlags,aiFlags,goalRadius;float distToGoal,desiredPitch,desiredYaw;vec3_t lastPathAngles;struct{int walkSpeed,runSpeed;}stats;Ent *goalEntity;};',
'struct Client{struct{vec3_t moveDir,velocity;}ps;};',
'struct Ent{Pose r;Client* client;AI* NPC;};using gentity_t=Ent;',
'static bool academy;bool G_CampaignIsAcademy(){return academy;}',
'float DotProduct(const float* a,const float*b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];}',
'float VectorLengthSquared(const float* a){return DotProduct(a,a);}',
'float VectorLength(const float* a){return sqrtf(VectorLengthSquared(a));}',
'void VectorScale(const float*a,float x,float*b){for(int i=0;i<3;i++)b[i]=a[i]*x;}',
'void VectorClear(float*a){for(int i=0;i<3;i++)a[i]=0;}void VectorCopy(const float*a,float*b){VectorScale(a,1,b);}',
'void VectorAdd(const float*a,const float*b,float*c){for(int i=0;i<3;i++)c[i]=a[i]+b[i];}',
'void VectorSubtract(const float*a,const float*b,float*c){for(int i=0;i<3;i++)c[i]=a[i]-b[i];}',
'float VectorNormalize(float*a){float f=VectorLength(a);if(f>0)VectorScale(a,1/f,a);return f;}',
'void AngleVectors(const float*,float*f,float*r,float*){VectorClear(f);VectorClear(r);f[0]=1;r[1]=-1;}',
'void vectoangles(const float* v,float*a){a[YAW]=atan2f(v[1],v[0])*180.f/3.14159265f;}',
'float AngleNormalize360(float x){return x<0?x+360.f:x;}'
];
const test=[
'int main(){int cases=0;for(float fraction : {0.5f,0.75f,1.0f})for(int ja=0;ja<=1;ja++)for(int walk=0;walk<=1;walk++)',
' for(int x:{-160,-60,0,45,120})for(int y:{-74,0,92})for(int z:{-145,-9,0,8,66,100})',
' for(int vx:{-80,0,64,120})for(int vz:{-88,0,74}){',
'  academy=ja; AI a={};a.stats={90,300};a.goalRadius=12;a.scriptFlags=walk?SCF_WALKING:SCF_RUNNING;',
'  Client client={};Ent actor={},goal={};actor.NPC=&a;actor.client=&client;a.goalEntity=&goal;',
'  client.ps.velocity[0]=float(vx);client.ps.velocity[2]=float(vz);',
'  vec3_t dir={float(x),float(y),float(z)};VectorCopy(dir,goal.r.currentOrigin);a.distToGoal=VectorNormalize(dir);',
'  if(!a.distToGoal||(!x&&!y))continue;',
'  usercmd_t cmd={};cmd.upmove=5;NPC_SteerCinematicPoint(&actor,&cmd,dir,ja?fraction:1.0f);',
'  double zz=std::abs(z)<10?0:z,len=std::hypot(double(x),double(y),zz),cap=walk?90:300;',
'  double request=(ja?fraction:1.0)*cap*std::min(1.0,len/48);if(!ja)zz=0;',
'  double mag=std::hypot(double(x),double(y),zz),dz=ja?vz:0;',
'  double dx=request*x/mag-vx,dy=request*y/mag,dz2=request*zz/mag-dz;',
'  double scale=std::min(1.0,150.0/std::hypot(dx,dy,dz2));',
'  double v[]={vx+scale*dx,scale*dy,dz+scale*dz2};',
'  double vlen=std::hypot(v[0],v[1],v[2]);',
'  for(int i=0;i<3;i++){double expected=vlen<10?0:v[i]/vlen;assert(std::abs(client.ps.moveDir[i]-expected)<.0001);}',
'  if(ja){assert(cmd.upmove==0);assert((cmd.buttons&BUTTON_WALKING?1:0)==(std::min(vlen,cap)<95.0));}',
'  else{assert(!client.ps.moveDir[2]);assert(cmd.upmove==5);}',
'  ++cases;',
' }std::printf("Verified %d incline, walk, run, air and legacy movement inputs.\\n",cases);',
'}'
];
fs.writeFileSync(out,[...stub,...['NPC_CommandForDirection','G_UcmdMoveForDir','NPC_CampaignGoalSpeed','NPC_SteerCinematicPoint'].map(body),...test,''].join('\n'),{flag:'wx'});
