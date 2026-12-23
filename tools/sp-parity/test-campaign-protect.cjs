// node test-campaign-protect.cjs <codemp/game folder> <fresh.cpp>
'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const [root,out]=process.argv.slice(2);
const read=n=>fs.readFileSync(path.join(root,n+'.c'),'latin1').replaceAll('\r','');
const w=read('w_force'),g=read('g_combat');
function fn(text,name){
 const i=text.indexOf(name+'( '),start=text.lastIndexOf('\n',i)+1,end=text.indexOf('\n}',i);
 assert(i>=0&&end>start,'missing '+name);return text.slice(start,end+2);
}
const charge=w.match(/if \( forcePower == FP_PROTECT && G_CampaignIsAcademy\(\) \)\n\t\{\n\t\tif \( !self->NPC \)[^{}]*\n\t\}/)?.[0];
assert(charge);
assert.match(w,/case FP_PROTECT:\s+if \( G_CampaignIsAcademy\(\) \)\s+break;\s+if \(self->client->ps.fd.forcePowerDebounce/);
assert.match(w,/if \( G_CampaignIsAcademy\(\) \)\s+duration = AcademyProtectDuration/);
assert.match(w,/if \( G_CampaignIsAcademy\(\) \)\s+\{\s+AcademyStartProtect\( self \);\s+return;/);
const incoming=g.indexOf('const int reduced = G_AcademyProtectDamage(');
assert(incoming>0&&incoming<g.indexOf('asave = CheckArmor (targ, take, dflags);'));
assert.match(g,/if \(take && targ->client && .*FP_PROTECT.*!G_CampaignIsAcademy\(\)\)/);
const damage=fn(g,'G_AcademyProtectDamage'),mods=[...damage.matchAll(/case (MOD_\w+):/g)].map(m=>m[1]);
const code=`
#ifdef NDEBUG
#error Enable assertions
#endif
#include <cassert>
#include <cmath>
#include <cstring>
#define VectorClear(a) memset((a),0,sizeof(a))
enum { FORCE_LEVEL_1=1,FORCE_LEVEL_2,FORCE_LEVEL_3,FORCE_LEVEL_4 };
enum { FP_PROTECT,FP_SPEED,FP_SEE,FP_RAGE,FP_ABSORB };
enum { PMF_TIME_KNOCKBACK=1,NPCAI_DIE_ON_IMPACT=2,ENTITYNUM_NONE=1023,SETANIM_BOTH=3,SETANIM_TORSO=1,
 BOTH_FORCE_PROTECT=31,BOTH_FORCE_PROTECT_FAST=32,SETANIM_FLAG_HOLD=1,SETANIM_FLAG_OVERRIDE=2,CHAN_ITEM,TRACK_CHANNEL_3 };
enum { ${mods.join(',')},MOD_UNRELATED };
struct playerState_t {
 struct {int forcePowersActive,forcePowerLevel[8],forcePower;} fd;
 int forceAllowDeactivateTime,saberLockTime,groundEntityNum,speed,weaponTime,torsoTimer,pm_flags,pm_time;
 float velocity[3],moveDir[3];
};
struct Client {playerState_t ps;struct {int cmd;} pers;};
struct NPC_t {int aiFlags;};
struct gentity_t {Client *client;NPC_t *NPC;int painDebounceTime,aimDebounceTime;};
struct {int time;} level;
int protectLoopSound=2,pose,body,sounds;
bool G_CampaignIsAcademy(){return true;}
int G_SoundIndex(const char*){return 1;}
void G_Sound(gentity_t *,int,int){sounds++;}
void G_SetAnim(gentity_t *self,int*,int p,int a,int flags,int){
 pose=a;body=p;self->client->ps.torsoTimer=775;assert(flags==3);
}
void WP_ForcePowerStop(gentity_t *self,int p){self->client->ps.fd.forcePowersActive&=~(1<<p);}
${fn(w,'AcademyProtectCost')}
${fn(w,'AcademyProtectDuration')}
void WP_ForcePowerStart(gentity_t *self,int forcePower,int overrideAmt){
 if(self->client->ps.fd.forcePower<AcademyProtectCost(overrideAmt))return;
 self->client->ps.fd.forcePowersActive|=1<<forcePower;
 ${charge}
}
${fn(w,'AcademyStartProtect')}
${damage}
int main(){
 level.time=5000;
 Client client={};NPC_t npc={};gentity_t ent={&client};
 auto &ps=client.ps;
 assert(AcademyProtectCost(0)==30&&AcademyProtectCost(12)==12);
 assert(AcademyProtectDuration(1)==10000&&AcademyProtectDuration(2)==15000&&AcademyProtectDuration(3)==20000);
 for(int k=1;k<=4;k++){
  ps={};ps.fd.forcePowerLevel[FP_PROTECT]=k;
  for(int hit=1;hit<=500;hit++){
   int ref=hit==1?0:(hit*(4-k)+3)/4;
   assert(G_AcademyProtectDamage(&ent,&ent,hit,MOD_SABER)==ref);
   assert(G_AcademyProtectDamage(&ent,&ent,hit,MOD_ROCKET_SPLASH)==ref);
   assert(G_AcademyProtectDamage(&ent,nullptr,hit,MOD_CRUSH)==ref);
   assert(G_AcademyProtectDamage(&ent,&ent,hit,MOD_CRUSH)==hit);
   assert(G_AcademyProtectDamage(&ent,&ent,hit,MOD_UNRELATED)==hit);
  }
  ps.fd.forcePower=30;pose=body=sounds=0;
  ps.fd.forcePowersActive=(1<<FP_ABSORB)|(1<<FP_RAGE);
  ps.velocity[0]=10;AcademyStartProtect(&ent);
  assert(!ps.fd.forcePower&&sounds==2&&ps.forceAllowDeactivateTime==5500);
  assert(ps.fd.forcePowersActive==((1<<FP_ABSORB)|(1<<FP_PROTECT)));
  if(k==1)assert(body==SETANIM_BOTH&&pose==BOTH_FORCE_PROTECT&&!ps.velocity[0]&&ps.pm_time==775&&ent.aimDebounceTime==5775);
  if(k==2)assert(body==SETANIM_TORSO&&pose==BOTH_FORCE_PROTECT_FAST&&ps.velocity[0]==10&&!ps.pm_time);
  if(k>=3)assert(!pose&&!ps.weaponTime);
 }
 ent.NPC=&npc;npc.aiFlags=NPCAI_DIE_ON_IMPACT;
 ps={};ps.fd.forcePowerLevel[FP_PROTECT]=1;ps.fd.forcePower=80;AcademyStartProtect(&ent);
 assert(ps.fd.forcePower==80&&ent.painDebounceTime==5775&&ps.forceAllowDeactivateTime==6500);
 assert(G_AcademyProtectDamage(&ent,nullptr,99,MOD_FALLING)==99);
 ps={};ps.fd.forcePower=29;pose=sounds=0;AcademyStartProtect(&ent);assert(!pose&&!sounds);
}
`;
fs.writeFileSync(out,code,{flag:'wx'});
