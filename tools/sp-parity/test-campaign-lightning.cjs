// node test-campaign-lightning.cjs <codemp/game folder> <new.cpp>
// Compile and run with assertions enabled.
'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const [root,out]=process.argv.slice(2);
const read=n=>fs.readFileSync(path.join(root,n),'latin1').replaceAll('\r','');
const a=read('NPC_AI_AssassinDroid.c'),w=read('w_force.c'),g=read('g_combat.c'),h=read('g_local.h');
function fn(text,name){
 const i=text.indexOf(name+'( '),start=text.lastIndexOf('\n',i)+1,end=text.indexOf('\n}',i);
 assert(i>=0&&end>start,'missing '+name);return text.slice(start,end+2);
}
const flag=h.match(/^#define DAMAGE_JA_LIGHTNING\s+(0x[0-9a-f]+)/mi);
assert.ok(flag);
const bits=Array.from(h.matchAll(/^#define DAMAGE_\w+[ \t]+(0x[0-9a-f]+)/gmi),m=>Number(m[1]));
assert.equal(bits.filter(v=>v&Number(flag[1])).length,1);
assert.ok(g.includes('AssassinDroid_CheckArmor( targ, take, mod, dflags )'));
assert.ok(w.includes('!self->NPC && traceEnt->s.eType == ET_NPC && G_CampaignIsAcademy()'));
assert.ok(w.includes('academy ? DAMAGE_JA_LIGHTNING : 0, MOD_FORCE_DARK'));
assert.ok(w.includes('ForceLightningDamage( self, traceEnt, dir, dist, dot, ent_org )'));
assert.ok(w.includes('ForceLightningDamage( self, traceEnt, forward, 0, 0, tr.endpos )'));
const armor=fn(a,'AssassinDroid_CheckArmor'),mods=[...new Set(armor.match(/MOD_\w+/g))];
const code=`
#include <cassert>
#include <initializer_list>
${flag[0]}
enum { ${mods.join(', ')} };
enum {FP_LIGHTNING=0, FORCE_LEVEL_2=2, BOTH_FORCE_2HANDEDLIGHTNING=10,
 BOTH_FORCE_2HANDEDLIGHTNING_START, BOTH_FORCE_2HANDEDLIGHTNING_HOLD,
 BOTH_FORCE_2HANDEDLIGHTNING_RELEASE,STAT_ARMOR=0,FL_SHIELDED=4};
struct playerState_t { struct {int forcePowerLevel[1];} fd; int torsoAnim,stats[1]; };
struct gclient_t {playerState_t ps;};
struct gentity_t {gclient_t *client; int flags;};
int roll;
int Q_irand(int lo,int hi){ assert(lo==1&&hi==3); return roll; }
${fn(w,'AcademyLightningDamage')}
${fn(w,'AcademyLightningAfterAbsorb')}
${armor}
int main(){
 gclient_t c={};gentity_t d={&c,FL_SHIELDED};auto &ps=c.ps;
 for(int k=1;k<=2;k++)for(roll=1;roll<=3;roll++){
  ps.fd.forcePowerLevel[FP_LIGHTNING]=k;
  assert(AcademyLightningDamage(&ps,0,0)==roll);
 }
 ps.fd.forcePowerLevel[FP_LIGHTNING]=3;
 for(int dist:{0,99,100,101,199,200,201,450})
 for(float dot:{0.5f,0.7f,0.71f,0.9f,0.91f,1.f})
 for(int anim:{0,9,10,11,12,13,14}){
  ps.torsoAnim=anim;
  int ref=1+(dist<100)+(dist<200)+(dot>0.9f)+(dot>0.7f);
  if(anim>=10&&anim<=13)ref*=2;
  int n=AcademyLightningDamage(&ps,float(dist),dot);
  assert(n==ref);
  for(int rank=-1;rank<=3;rank++){
   int after=rank==0?0:rank==1?ref/4:rank==2?ref/2:ref;
   assert(AcademyLightningAfterAbsorb(n,rank)==after);
  }
 }
 for(int shield:{0,4})for(int armor:{0,1,7,249,250})for(int n=1;n<=10;n++){
  d.flags=shield;ps.stats[0]=armor;
  assert(AssassinDroid_CheckArmor(&d,n,MOD_FORCE_DARK,0)==n&&ps.stats[0]==armor);
  int saved=shield?(n<armor?n:armor):0;
  assert(AssassinDroid_CheckArmor(&d,n,MOD_FORCE_DARK,DAMAGE_JA_LIGHTNING)==saved);
  assert(ps.stats[0]==armor-saved);
  assert(AssassinDroid_CheckArmor(&d,n,MOD_SABER,0)==(shield?n:3*n/4));
  assert(AssassinDroid_CheckArmor(&d,n,MOD_DEMP2,0)==0);
  assert(ps.stats[0]==(shield?0:armor));
 }
}
`;
fs.writeFileSync(out,code,{flag:'wx'});
