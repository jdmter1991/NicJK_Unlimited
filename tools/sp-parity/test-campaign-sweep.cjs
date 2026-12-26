// Compile the actual trace endpoint function, preserving other gametypes.
'use strict';
const fs=require('node:fs'),assert=require('node:assert/strict');
const [file,out]=process.argv.slice(2);
const src=fs.readFileSync(file,'latin1').replaceAll('\r','');
const start=src.indexOf('static void SaberDamageTraceEnd('),end=src.indexOf('\n}',start);
const dist=src.match(/^#define\s+SABER_EXTRAPOLATE_DIST\s+(\S+)/m);
assert(start>0&&end>start&&dist);
assert.match(src,/SaberDamageTraceEnd\( saberStart, saberEnd, extrapolate, G_CampaignIsAcademy\(\), saberEndExtrapolated \);\s+JP_Trace\(&tr, saberStart, saberTrMins, saberTrMaxs, saberEndExtrapolated/);
assert.match(src,/if \( G_CampaignIsAcademy\(\) \)\s+VectorSubtract\( lastValidEnd, lastValidStart, dir \);/);
const code=[
 '#include <cassert>','#include <cmath>','#include <cstdio>',
 'using qboolean=int;using vec3_t=float[3];',
 '#define SABER_EXTRAPOLATE_DIST '+dist[1],
 'static void VectorCopy(const vec3_t a,vec3_t b){for(int i=0;i<3;i++)b[i]=a[i];}',
 'static void VectorSubtract(const vec3_t a,const vec3_t b,vec3_t c){for(int i=0;i<3;i++)c[i]=a[i]-b[i];}',
 'static void VectorMA(const vec3_t a,float k,const vec3_t b,vec3_t c){for(int i=0;i<3;i++)c[i]=a[i]+k*b[i];}',
 'static void VectorNormalize(vec3_t a){float n=std::sqrt(a[0]*a[0]+a[1]*a[1]+a[2]*a[2]);if(n)for(int i=0;i<3;i++)a[i]/=n;}',
 src.slice(start,end+2),
 'int main(){',
 '  int cases=0;',
 '  for(int x=-4;x<=4;x++)for(int y=-4;y<=4;y++)for(int z=-4;z<=4;z++)',
 '  for(int length=1;length<=64;length*=4)for(int ja=0;ja<=1;ja++)for(int ext=0;ext<=1;ext++){',
 '   const vec3_t a={1440.f,-16.f,-3688.f},v={float(x*length),float(y*length),float(z*length)};',
 '   vec3_t b,out;for(int i=0;i<3;i++)b[i]=a[i]+v[i];',
 '   SaberDamageTraceEnd(a,b,ext,ja,out);',
 '   double n=std::sqrt(double(v[0])*v[0]+double(v[1])*v[1]+double(v[2])*v[2]);',
 '   for(int i=0;i<3;i++){double expected=ext&&n?(ja?b[i]:a[i])+16.0*v[i]/n:b[i];assert(std::abs(out[i]-expected)<0.0003);}',
 '   cases++;',
 '  }',
 '  std::printf("%d saber trace endpoints passed\\n",cases);',
 '}'
].join('\n');
fs.writeFileSync(out,code+'\n',{flag:'wx'});
