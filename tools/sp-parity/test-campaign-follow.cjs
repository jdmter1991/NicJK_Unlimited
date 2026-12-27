// node test-campaign-follow.cjs <game/g_camera.c> <cgame/cg_camera.c> <fresh.cpp>
'use strict';
const fs=require('node:fs'),assert=require('node:assert/strict');
const [game,client,out]=process.argv.slice(2);
const read=f=>fs.readFileSync(f,'latin1').replaceAll('\r','');
const cg=read(client),g=read(game);
const i=cg.indexOf('static void CG_CampaignFollowView('),j=cg.indexOf('\n}',i);
assert(i>0&&j>i);
assert.match(g,/VectorCopy\( center, cam.subjectPos \);\s+cam.hasFollowPoint = qtrue;/);
assert.match(g,/cam.hasFollowPoint = qfalse;\s+if \( g_inCamera \)/);
assert.match(g,/camEnt->s.apos.trDelta\[2\] = 0.0f;[^]*?!skippingCinematic && G_CampaignIsAcademy\(\)[^]*?VectorCopy\( cam.subjectPos, camEnt->s.boneAngles1 \);/);
assert.match(cg,/CG_CampaignFollowView\( cur->apos.trDelta\[2\] > 0.0f && cent == CG_ScriptCameraEnt\(\) [^]*?CG_CampaignCameraShake\( cent, org, ang \);/);
const src=`#include <cassert>
#include <cmath>
#include <cstring>
typedef float vec3_t[3];
enum {CAMF_SKIPPING=2};
struct entityState_t {int number,generic1; struct {vec3_t trDelta;} apos;vec3_t boneAngles1;};
static struct {int time;float frameInterpolation;} cg;
static void VectorCopy(const float *a,float *b){memcpy(b,a,sizeof(vec3_t));}
static void VectorSubtract(const float *a,const float *b,float *c){for(int i=0;i<3;i++)c[i]=a[i]-b[i];}
static float AngleNormalize180(float x){return x-360*floorf((x+180.0f)/360);}
static void vectoangles(const float *dir,float *a){
 a[0]=-atan2f(dir[2],hypotf(dir[0],dir[1]))*57.29578f;
 a[1]=atan2f(dir[1],dir[0])*57.29578f;a[2]=0;
}
${cg.slice(i,j+2)}
static void near(float v,float target){assert(fabsf(AngleNormalize180(v-target))<0.003f);}
int main(){
 vec3_t org={0,0,0},a={};
 entityState_t cur={};cur.number=47;cur.generic1=1;cur.apos.trDelta[2]=100;
 cur.boneAngles1[0]=1;cur.boneAngles1[1]=1;
 int checked=0;
 for(int step=1;step<=100;step++)for(int n=-180;n<=180;n+=5){
  CG_CampaignFollowView(nullptr,nullptr,nullptr,nullptr);
  cg.time=900; a[0]=0;a[1]=n;
  CG_CampaignFollowView(&cur,nullptr,org,a);near(a[1],(float)n);
  cg.time+=step;CG_CampaignFollowView(&cur,nullptr,org,a);
  float expect=n+AngleNormalize180(45.f-n)*step/100.f;
  near(a[1],expect);
  a[1]=179;CG_CampaignFollowView(&cur,nullptr,org,a);near(a[1],expect);
  cg.time+=101;a[1]=-37;CG_CampaignFollowView(&cur,nullptr,org,a);near(a[1],-37);
  cg.time+=10;cur.generic1+=4;a[1]=125;CG_CampaignFollowView(&cur,nullptr,org,a);near(a[1],125);
  ++checked;
 }
 assert(checked==7300);
 auto next=cur;next.boneAngles1[1]=-1;
 cg.frameInterpolation=.5f;cg.time+=50;
 CG_CampaignFollowView(&cur,&next,org,a);near(a[1],62.5f);
 cg.time+=50;next.generic1+=4;
 CG_CampaignFollowView(&cur,&next,org,a);near(a[1],53.75f);
 cg.time+=50;cur.generic1|=CAMF_SKIPPING;a[1]=-44;
 CG_CampaignFollowView(&cur,nullptr,org,a);near(a[1],-44);
 cur.generic1&=~CAMF_SKIPPING;cg.time+=50;
 CG_CampaignFollowView(&cur,nullptr,org,a);near(a[1],-44);
 cg.time-=1;a[1]=89;CG_CampaignFollowView(&cur,nullptr,org,a);near(a[1],89);
 cg.time++;cur.number++;a[1]=0;CG_CampaignFollowView(&cur,nullptr,org,a);near(a[1],0);
 cur.apos.trDelta[2]=0;cg.time+=50;
 CG_CampaignFollowView(&cur,nullptr,org,a);near(a[1],0);
}
`;
fs.writeFileSync(out,src,{flag:'wx'});
