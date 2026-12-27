// Compare both engines with identical random draws instead of treating
// unrelated draws as evidence that the underlying camera has moved.
'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const [client,spGame,out]=process.argv.slice(2);
const read=file=>fs.readFileSync(file,'latin1').replaceAll('\r','');
const nic=read(path.join(client,'cg_camera.c')),sp=read(path.join(spGame,'../cgame/cg_camera.cpp'));
function block(code,name){
 const i=code.indexOf(name),j=code.indexOf('\n}',i);
 assert(i>=0&&j>i,'Missing '+name);
 return code.slice(i,j+2);
}
const src=[
 '#include <cassert>','#include <cstdio>','#include <cmath>','#include <cstdint>',
 'using vec3_t=float[3];enum {CAMF_ON=1};',
 'struct entityState_t {int generic1;struct {int trTime,trDuration;vec3_t trDelta;}pos,apos;};',
 'struct centity_t{entityState_t currentState;};',
 'struct shake_t{int shake_duration,shake_start;float shake_intensity,FOV,FOV2;};',
 'static shake_t client_camera,cgScreenEffects;static struct{int time;}cg;',
 'static uint32_t seed;static int calls;',
 'float Q_flrand(float lo,float hi){++calls;seed=seed*1664525u+1013904223u;return lo+(hi-lo)*float(seed>>8)/16777216.0f;}',
 'void VectorAdd(const vec3_t a,const vec3_t b,vec3_t result){for(int k=0;k<3;k++)result[k]=a[k]+b[k];}',
 block(nic,'static float CG_CampaignCameraFOVAvg('),block(nic,'static void CG_CampaignCameraShake('),
 block(sp,'void CGCam_UpdateShake( vec3_t origin, vec3_t angles )\n{'),
 'int main(){ int count=0;',
 ' for(int angle=15;angle<=165;angle+=15)for(int amp=0;amp<=12;amp+=2)for(int t=0;t<=1700;t+=5){',
 '  centity_t ent={};entityState_t &s=ent.currentState;s.generic1=CAMF_ON;',
 '  client_camera.shake_start=s.pos.trTime=500;client_camera.shake_duration=s.pos.trDuration=1500;',
 '  client_camera.FOV=angle-10;client_camera.FOV2=angle+10;s.apos.trDelta[1]=angle;',
 '  client_camera.shake_intensity=s.apos.trDelta[0]=amp;cg.time=500+t;',
 '  vec3_t a={50,200,30},b={50,200,30},c={10,45,-8},d={10,45,-8};',
 '  seed=100+count;calls=0;CGCam_UpdateShake(a,c);const int n=calls;',
 '  seed=100+count;calls=0;CG_CampaignCameraShake(&ent,b,d);assert(n==calls);',
 '  for(int j=0;j<3;j++){assert(std::abs(a[j]-b[j])<.0001f);assert(std::abs(c[j]-d[j])<.0001f);}',
 '  count++;}std::printf("Verified %d SP shake samples with paired random draws.\\n",count);}'
];
fs.writeFileSync(out,src.join('\n')+'\n',{flag:'wx'});
