// Usage: node test-campaign-saber.cjs <NicJK root> <new .cpp path>
// Compile the emitted C++ with assertions enabled and run the executable.
'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const root=path.join(process.argv[2],'codemp','game');
const read=f=>fs.readFileSync(path.join(root,f),'latin1').replace(/\r/g,'');
const w=read('w_saber.c');
assert.match(read('g_xcvar.h'),/XCVAR_DEF\(\s*g_saberDamageCapping,\s*"1",\s*NULL,\s*CVAR_CHEAT,\s*qfalse\s*\)/);
const start=w.indexOf('static float SaberCampaignDamage('),end=w.indexOf('void WP_SaberDoHit(',start);
assert(start>0&&end>start);
const unit=w.slice(start,end);
assert(unit.includes('void WP_SaberApplyDamage('));
const code=`
#ifdef NDEBUG
#error Enable assertions for this test
#endif
#include <cassert>
enum { WP_NONE, WP_SABER, CLASS_JEDI, CLASS_REBORN, CLASS_SHADOWTROOPER, MOD_SABER, GT_SINGLE_PLAYER };
enum { DAMAGE_NO_DISMEMBER=1, DAMAGE_NO_KNOCKBACK=4, DAMAGE_DEATH_KNOCKBACK=128, MAX_CLIENTS=32 };
enum { NPCAI_BOSS_CHARACTER=1, NPCAI_SUBBOSS_CHARACTER=2 };
typedef bool qboolean;
bool playingAcademy=true;
qboolean G_CampaignIsAcademy(){return playingAcademy;}
struct Cvar { int integer; float value; } g_npcspskill,g_saberDamageCapping,g_saberRealisticCombat,g_saberWallDamageScale;
struct { int gametype; } level;
struct Client { struct { int weapon,torsoAnim; } ps; int NPC_class; };
struct AI { int aiFlags; };
struct gentity_t { struct { int number; } s; Client* client; AI* NPC; } g_entities[64];
int numVictims,victimEntityNum[2],dismemberDmg[2],saberKnockbackFlags[2],dmgDir[2],dmgSpot[2];
float totalDmg[2],received[2];int flags[2],count;
bool SaberCampaignBrush(gentity_t*,gentity_t*){return false;}
bool BG_SuperBreakWinAnim(int n){return n==1;}
bool BG_StabDownAnim(int n){return n==2;}
void G_Damage(gentity_t* v,gentity_t*,gentity_t*,int,int,float dmg,int fl,int mod){
 assert(count<numVictims && v==g_entities+victimEntityNum[count] && mod==MOD_SABER);
 received[count]=dmg;flags[count++]=fl;
}
${unit}
int main(){
 Client pc={},nc={};AI ai={};
 gentity_t *p=&g_entities[7],*n=&g_entities[MAX_CLIENTS],*obj=&g_entities[MAX_CLIENTS+1];
 p->client=&pc;n->client=&nc;n->NPC=&ai;
 for(int i=0;i<64;i++)g_entities[i].s.number=i;
 level.gametype=GT_SINGLE_PLAYER;g_saberDamageCapping.integer=1;
 auto check=[](gentity_t* a,gentity_t* v,float expected,float incoming=150.0f){
  count=0;numVictims=1;victimEntityNum[0]=v->s.number;totalDmg[0]=incoming;
  saberKnockbackFlags[0]=DAMAGE_DEATH_KNOCKBACK|32;
  WP_SaberApplyDamage(a);
  assert(count==1&&received[0]==expected);
  assert(flags[0]==(DAMAGE_NO_DISMEMBER|32|(level.gametype==GT_SINGLE_PLAYER&&playingAcademy?DAMAGE_NO_KNOCKBACK:DAMAGE_DEATH_KNOCKBACK)));
 };
 const int minorIn[]={30,40,50,150},minorOut[]={75,60,45,30};
 const int bossIn[]={7,11,15,19},bossOut[]={25,20,15,10};
 for(int s=0;s<4;s++){
  g_npcspskill.integer=s;nc={};ai={};pc={};
  check(n,p,minorIn[s]);check(p,n,150);check(p,p,150);
  nc.ps.weapon=WP_SABER;check(p,n,minorOut[s]);
  nc.ps.weapon=WP_NONE;nc.NPC_class=CLASS_REBORN;check(p,n,minorOut[s]);
  nc.NPC_class=CLASS_JEDI;check(p,n,minorOut[s]);
  ai.aiFlags=NPCAI_SUBBOSS_CHARACTER;check(n,p,bossIn[s]);check(p,n,minorOut[s]);
  ai.aiFlags=NPCAI_BOSS_CHARACTER;check(n,p,bossIn[s]);check(p,n,bossOut[s]);
  ai={};nc.NPC_class=CLASS_SHADOWTROOPER;check(n,p,bossIn[s]);check(p,n,bossOut[s]);
  check(n,p,3.5f,3.5f);check(p,n,0,0);
  for(int anim=1;anim<=2;anim++){pc.ps.torsoAnim=nc.ps.torsoAnim=anim;check(p,n,150);check(n,p,150);}
  pc.ps.torsoAnim=nc.ps.torsoAnim=0;
  g_saberRealisticCombat.integer=1;check(p,n,150);check(n,p,150);g_saberRealisticCombat.integer=0;
  g_saberDamageCapping.integer=0;check(p,n,150);check(n,p,150);g_saberDamageCapping.integer=1;
  playingAcademy=false;check(p,n,bossOut[s]);check(n,p,bossIn[s]);nc.NPC_class=CLASS_REBORN;
  check(p,n,150);check(n,p,150);nc.NPC_class=CLASS_SHADOWTROOPER;playingAcademy=true;
  level.gametype=0;check(p,n,150);check(n,p,150);level.gametype=GT_SINGLE_PLAYER;
 }
 g_saberWallDamageScale.value=.5f;check(p,obj,75);
 numVictims=0;count=0;WP_SaberApplyDamage(p);assert(!count);
 numVictims=2;victimEntityNum[0]=MAX_CLIENTS;victimEntityNum[1]=7;
 totalDmg[0]=totalDmg[1]=150;WP_SaberApplyDamage(p);
 assert(count==2&&received[0]==10&&received[1]==150);
}
`;
fs.writeFileSync(process.argv[3],code,{flag:'wx'});
