// Compare the active and inactive blade envelopes against SP's elapsed time rule.
'use strict';
const fs=require('node:fs'),assert=require('node:assert/strict');
const [file,out]=process.argv.slice(2),src=fs.readFileSync(file,'latin1').replaceAll('\r','');
const start=src.indexOf('static void CG_CampaignBladeFrame('),end=src.indexOf('\n}',start);
assert(start>0&&end>start);
assert.match(src,/if \( cgs\.gametype == GT_SINGLE_PLAYER && CG_CampaignCameraOn\(\) && CG_CampaignAcademyMap\(\) \)\s*\{[^}]*CG_CampaignBladeFrame\([^}]*\}\s*else\s*\{\s*BG_SI_SetLengthGradual/);
const code=[
 '#include <cassert>','#include <cstdio>','#include <cmath>','#include <algorithm>',
 'using qboolean=int;struct bladeInfo_t{float lengthMax,desiredLength,length;int extendDebounce;};',
 'struct saberInfo_t{int numBlades;bladeInfo_t blade[4];};',
 src.slice(start,end+2),
 'int main(){ int n=0;',
 ' for(int msec : {1,7,10,16,25,33,50,100,150,500,1300})for(float len:{1.f,16.f,32.f,40.f,48.f,65.5f}){',
 ' saberInfo_t saber={3,{{len,-1,0,0},{len,0,len,0},{len,len/2,0,0},{len,-1,0,0}}};',
 ' for(int t=msec;t<=1300;t+=msec){',
 '  auto b=saber.blade;CG_CampaignBladeFrame(&saber,t,msec,false);',
 '  float expect=len*std::min(t,1000)/1000.f;',
 '  assert(std::fabs(b[0].length-expect)<.002f&&std::fabs(b[1].length-len+expect)<.002f);',
 '  assert(std::fabs(b[2].length-std::min(expect,len/2))<.002f&&b[3].length==0);',
 '  float last=b[0].length;CG_CampaignBladeFrame(&saber,t,msec,false);assert(b[0].length==last);++n;',
 ' }',
 ' }',
 ' saberInfo_t h={2,{{40,-1,0,0},{40,0,40,0}}};',
 ' CG_CampaignBladeFrame(&h,75,0,true);assert(h.blade[0].length==0&&h.blade[1].length==40);',
 ' CG_CampaignBladeFrame(&h,75,75,true);assert(h.blade[0].length==40&&h.blade[1].length==37);',
 ' h.blade[0].desiredLength=0;CG_CampaignBladeFrame(&h,125,50,false);assert(h.blade[0].length==38);',
 ' h.blade[0].desiredLength=-1;CG_CampaignBladeFrame(&h,150,25,false);assert(h.blade[0].length==39);',
 ' std::printf("Verified %d elapsed-time blade samples, duplicate draws, pause, reversal and super break.\\n",n);',
 '}'
].join('\n');
fs.writeFileSync(out,code+'\n');
