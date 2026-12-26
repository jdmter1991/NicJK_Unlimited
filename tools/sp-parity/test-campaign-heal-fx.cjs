// node test-campaign-heal-fx.cjs <cg_players.c> <fresh.cpp>
'use strict';
const fs=require('node:fs'),assert=require('node:assert/strict');
const [file,out]=process.argv.slice(2),src=fs.readFileSync(file,'latin1').replaceAll('\r','');
const start=src.lastIndexOf('typedef struct {',src.indexOf('} campaignHealPulse_t;'));
const end=src.indexOf('\n}',src.indexOf('static void CG_CampaignHeal('));
const map=src.indexOf('static qboolean CG_CampaignAcademyMap( void )');
const mapEnd=src.indexOf('\n}',map);
if(map!==-1)assert(mapEnd>map&&mapEnd<start);
assert(start>=0&&end>start);
assert.match(src,/if \( cgs.gametype == GT_SINGLE_PLAYER \)\s+CG_CampaignHeal\( cent \);/);
assert.match(src,/void CG_ResetPlayerEntity[^}]+campaignHealPulse\[cent->currentState.number\].end = 0;/);
const code=`
#ifdef NDEBUG
#error Enable assertions
#endif
#include <cassert>
#include <cstring>
#ifdef _WIN32
#define Q_stricmpn _strnicmp
#define Q_stricmp _stricmp
#else
#include <strings.h>
#define Q_stricmpn strncasecmp
#define Q_stricmp strcasecmp
#endif
#define ARRAY_LEN(x) int(sizeof(x)/sizeof(x[0]))
using qboolean=int;
enum { FP_HEAL=3,MAX_GENTITIES=32,EF_DEAD=2,qtrue=1,qfalse=0 };
struct entityState_t {int number,forcePowersActive,eFlags;};
struct centity_t {entityState_t currentState;void *ghoul2;float lerpOrigin[3];};
struct {int time;} cg;
struct {const char *rawmapname;} cgs;
struct MapInfo {const char *map;} academyMaps[]={{"yavin1"},{"vjun3"}};
int count[32],boltNum=12,registered=32;
struct Calls {
 int G2API_AddBolt(void *g,int model,const char *name){assert(g&&model==0&&!strcmp(name,"thoracic"));return boltNum;}
 int FX_RegisterEffect(const char *name){assert(!strcmp(name,"force/heal2"));return registered;}
 void FX_PlayBoltedEffectID(int id,float *org,void *g,int b,int num,int model,int loop,int rel){
  assert(id==32&&org&&g&&b==boltNum&&b>=0&&!model&&!loop&&rel);count[num]++;
 }
} api,*trap=&api;
${map===-1?'':src.slice(map,mapEnd+2)}
${src.slice(start,end+2)}
int main(){
 centity_t p={{1,8,0},&api,{}},r={{3,8,0},&api,{}};
 cgs.rawmapname="maps/kejim_post";
 CG_CampaignHeal(&p);assert(!count[1]);
 cgs.rawmapname="MAPS/Vjun3";
 for(cg.time=0;cg.time<5000;cg.time++){
  CG_CampaignHeal(&p);CG_CampaignHeal(&p);
  assert(count[1]==(cg.time<3000?cg.time/300+1:10));
  if(cg.time==120)CG_CampaignHeal(&r);
 }
 assert(count[3]==1);
 r.currentState.forcePowersActive=0;CG_CampaignHeal(&r);
 r.currentState.forcePowersActive=8;CG_CampaignHeal(&r);assert(count[3]==2);
 cg.time+=1150;CG_CampaignHeal(&r);assert(count[3]==3);
 r.currentState.eFlags=EF_DEAD;CG_CampaignHeal(&r);
 r.currentState.eFlags=0;CG_CampaignHeal(&r);assert(count[3]==4);
 cg.time=50;CG_CampaignHeal(&r);assert(count[3]==5);
 r.ghoul2=nullptr;cg.time+=300;CG_CampaignHeal(&r);
 r.ghoul2=&p;boltNum=-1;CG_CampaignHeal(&r);
 boltNum=1;registered=0;cg.time+=300;CG_CampaignHeal(&r);assert(count[3]==5);
 registered=32;cg.time+=300;CG_CampaignHeal(&r);assert(count[3]==6);
}
`;
fs.writeFileSync(out,code,{flag:'wx'});
