// node test-campaign-autodefense.cjs <w_saber.c> <fresh.cpp>
'use strict';
const fs=require('node:fs'),assert=require('node:assert/strict');
const [file,out]=process.argv.slice(2);
const src=fs.readFileSync(file,'latin1').replaceAll('\r','');
const a=src.indexOf('static qboolean SaberCampaignAutoDefense('),b=src.indexOf('\n}',a);
const entry=src.indexOf('void WP_SaberStartMissileBlockCheck('),end=src.indexOf('\n}',entry);
assert(a>0&&b>a&&entry>b&&end>entry);
const body=src.slice(entry,end+2);
assert.match(body,/if \( !SaberCampaignAutoDefense\( self \) \)\s+return;\s+GPZ_PUSH/);
assert.match(body,/WP_SaberStartMissileBlockCheck_GProfBody\(self, ucmd\);\s+GPZ_POP/);
const generated=`#include <cassert>
typedef int qboolean;
enum {qfalse,qtrue,ET_PLAYER,ET_NPC,SCF_IGNORE_ALERTS=8192};
enum bState_t { BS_DEFAULT,BS_STAND_GUARD,BS_PATROL,BS_STAND_AND_SHOOT,BS_HUNT_AND_KILL,
 BS_INVESTIGATE,BS_FOLLOW_LEADER,BS_JUMP,BS_CINEMATIC,BS_WAIT,BS_SEARCH,NUM_STATES };
struct gNPC_t { bState_t behaviorState,defaultBehavior,tempBehavior; int scriptFlags; };
struct gentity_t { struct { int eType; } s; gNPC_t *NPC; };
struct usercmd_t {};
int campaign,calls,depth;
int G_CampaignIsAcademy(){return campaign;}
#define GPZ_PUSH(x) ++depth
#define GPZ_POP() --depth
void WP_SaberStartMissileBlockCheck_GProfBody(gentity_t*, usercmd_t*){++calls;}
${src.slice(a,b+2)}
${body}
int main(){
 gNPC_t npc={};
 gentity_t ent={{ET_NPC},&npc};
 int total=0;
 for(int mode=0;mode<2;mode++)
 for(int player=0;player<2;player++)
 for(int ignore=0;ignore<2;ignore++)
 for(int normal=0;normal<NUM_STATES;normal++)
 for(int temp=0;temp<NUM_STATES;temp++)
 for(int fallback=0;fallback<NUM_STATES;fallback++){
  campaign=mode;ent.s.eType=player?ET_PLAYER:ET_NPC;
  npc={bState_t(normal),bState_t(fallback),bState_t(temp),ignore?SCF_IGNORE_ALERTS:0};
  int active=temp?temp:normal?normal:fallback;
  bool allowed=player||!campaign||(!ignore&&active<=BS_FOLLOW_LEADER);
  calls=0;
  WP_SaberStartMissileBlockCheck(&ent,nullptr);
  assert(calls==int(allowed)&&depth==0);
  assert(npc.behaviorState==normal&&npc.tempBehavior==temp&&npc.defaultBehavior==fallback);
  ++total;
 }
 assert(total==10648);
 ent.NPC=nullptr;ent.s.eType=ET_NPC;campaign=1;
 assert(!SaberCampaignAutoDefense(&ent));
 ent.s.eType=ET_PLAYER;
 assert(SaberCampaignAutoDefense(&ent));
}
`;
fs.writeFileSync(out,generated,{flag:'wx'});
