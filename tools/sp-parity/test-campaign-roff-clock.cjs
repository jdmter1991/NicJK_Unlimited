// Compare the continuous trajectory clock to OpenJK's capture timestamps.
// A held SP frame still interpolates from the last consumed sample.
'use strict';
const fs=require('node:fs'),assert=require('node:assert/strict');
const [file,out]=process.argv.slice(2);
const src=fs.readFileSync(file,'latin1').replaceAll('\r','');
function body(name){
 const i=src.search(new RegExp('static (int|float) '+name+'\\(')),j=src.indexOf('\n}',i);
 assert(i>0&&j>i,name);return src.slice(i,j+2);
}
assert(src.includes('Cam_RoffTime( camRoffs[cam.roff - 1].mFrameTime )'));
assert.equal(src.split('Cam_RoffDelta( cam.angles2[i] )').length,2);
assert(src.includes('AngleNormalize360( cam.angles[i] + cam.angles2[i] )'));
assert(src.includes('VectorAdd( cam.angles, cam.angles2, cam.angles )'));
fs.writeFileSync(out,[
'#include <cassert>','#include <cstdio>','#include <cmath>','#include <initializer_list>',
'using qboolean=bool; static bool academy=true,skip=false,g_inCamera=true;',
'static int firstCameraPlayerTime,cinematicScriptStart;',
'static struct {int time,newSession;} level;',
'bool G_CampaignSkippingCinematic(){return skip;} bool G_CampaignIsAcademy(){return academy;} void Cam_RecordPlayerStart(){}',
body('Cam_ScriptTime'),body('Cam_BlendTime'),body('Cam_RoffTime'),body('Cam_RoffDelta'),
'// At 50 ms a frame, a client near extrapolation backs off 2 ms, then',
'// advances by 1 ms until it is once more within the 5 ms threshold.',
'int delay(int n){return n<=1 ? 0 : n<=4 ? 2*(n-1) : 5+(n-5)*2%3;}',
'int main(){int samples=0,stutters=0;firstCameraPlayerTime=1150;cinematicScriptStart=1175;',
' for(int fresh:{0,1})for(int tick=5;tick<=260;++tick){',
'  level.newSession=fresh;level.time=firstCameraPlayerTime+(tick-1)*50+25;',
'  int n=tick-(fresh?1:4),command=level.time,epoch=Cam_RoffTime(50);',
'  int previous=command-50-delay(n-1),next=previous,frame=-1,last=0;',
'  // The unjittered phase must be correct even on a render that',
'  // consumes two samples and then none. A camera that joined during',
'  // CL_AdjustTimeDelta starts a tick later than a steady-state path.',
'  assert(epoch==command-6-(delay(n-1)>=5?50:0));',
'  for(int j=0;j<90;++j){',
'   int now=command+j*50-delay(n+j);',
'   while(next<=now){frame++;next+=50;last=now;}',
'   if(j<2)continue;',
'   int phase=50*frame+(now-last);',
'   int delta=now-epoch-phase;',
'   if(std::abs(delta)>(n+j<4?6:1)){',
'    // The SP fixed-time renderer sometimes holds a near-complete',
'    // frame, consumes one delta, then catches up on the next tick.',
'    // Report this separately. The shared path clock stays continuous.',
'    assert(delay(n-1)==5&&delay(n+j)==6&&delta==50);++stutters;',
'   }else ++samples;',
'  }',
'  academy=false;assert(Cam_RoffTime(50)==level.time);academy=true;',
'  skip=true;assert(Cam_RoffTime(50)==level.time);skip=false;',
' }',
' level.newSession=0;level.time=1525;assert(Cam_RoffTime(50)==1519);',
' level.newSession=1;assert(Cam_RoffTime(50)==1469);',
' level.newSession=0;level.time=cinematicScriptStart=1175;assert(Cam_RoffTime(50)==-575);',
' level.time=cinematicScriptStart=1575;assert(Cam_RoffTime(50)==1569);',
' firstCameraPlayerTime=-1;assert(Cam_RoffTime(50)==1575);',
' for(int i=-7200;i<=7200;i++){',
'  float angle=i/10.0f;academy=false;assert(Cam_RoffDelta(angle)==angle);academy=true;',
'  float d=Cam_RoffDelta(angle);assert(std::abs(d)<=180.0f);',
'  assert(std::abs(std::remainder(d-angle,360.0f))<.0001f);',
'  if(std::abs(angle)<=180.0f)assert(d==angle);',
'  for(int f=0;f<=50;f+=5){float a=d*f/50.0f;assert(std::abs(a)<=180.0f);}',
' }',
' assert(std::abs(Cam_RoffDelta(-358.3f)-1.7f)<.0001f);',
' assert(std::abs(Cam_RoffDelta(-357.4f)-2.6f)<.0001f);',
' assert(std::abs(Cam_RoffDelta(-358.7f)-1.3f)<.0001f);',
' std::printf("Verified 14401 rotation deltas and 512 path starts. %d steady samples, %d fixed-time SP catch-up differences.\\n",samples,stutters);',
'}',''].join('\n'),{flag:'wx'});
