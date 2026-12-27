// Pass a checkout path and a fresh .cpp filename. Build with assertions enabled.
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const [root,out]=process.argv.slice(2);
const source=fs.readFileSync(path.join(root,'codemp/cgame/cg_camera.c'),'latin1').replaceAll('\r','');
const i=source.indexOf('static float CG_CampaignLerpAngle('),j=source.indexOf('\n}',i);
assert(i>=0&&j>i&&source.includes('ang[i] = CG_CampaignLerpAngle( cur->apos.trBase[i], next->apos.trBase[i], f );'));
const code=['#include <cassert>','#include <cmath>',source.slice(i,j+2),String.raw`
static void check(float a,float b,float delta){
 for(int i=0;i<=100;i++){
  const float f=i/100.f;
  const float v=CG_CampaignLerpAngle(a,b,f);
  assert(fabsf(v-(a+delta*f))<0.00025f);
  assert(fabsf(v-a)<=180.00025f);
 }
}
int main(){
 check(0,0,0);check(2,58,56);check(179,-179,2);check(-179,179,-2);
 check(90,-90,-180);check(-90,90,180);
 check(-363.39f,356.47f,-.14f);check(356.47f,-363.39f,.14f);
 check(10,1090,0);check(-10,-1090,0);
 for(int k=-5;k<=5;k++)for(int n=-5;n<=5;n++){
  check(k*360.f+30.f,n*360.f-41.f,-71.f);
  check(k*360.f-80.f,n*360.f-115.f,-35.f);
 }
}
`].join('\n');
fs.writeFileSync(out,code,{flag:'wx'});
