// Pass a checkout path and fresh .cpp filename. Build with assertions enabled.
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const [root,out]=process.argv.slice(2);
const game=n=>fs.readFileSync(path.join(root,'codemp/game',n+'.c'),'latin1').replaceAll('\r','');
const src=game('g_combat'),missiles=game('g_missile');
function fn(text,start){
 const i=text.indexOf(start),j=text.indexOf('\n}',i);assert(i>=0&&j>i);
 return text.slice(i,j+2);
}
const armor=fn(src,'int CheckArmor (gentity_t *ent, int damage, int dflags)\n{');
const modifier=fn(src,'static int G_CampaignBlasterDamage( int damage, int hitLoc )');
const dmg=fn(src,'void G_Damage( gentity_t *targ, gentity_t *inflictor, gentity_t *attacker, vec3_t dir');
assert(dmg.includes('mod != MOD_CONC && mod != MOD_CONC_ALT'));
assert(dmg.indexOf('take -= asave;')>=0&&dmg.indexOf('take = G_CampaignBlasterDamage(')>dmg.indexOf('take -= asave;'));
assert(missiles.includes('ent->methodOfDeath == MOD_BLASTER && ent->s.weapon == WP_BLASTER'));
const code=['#include <cassert>','#include <cmath>',
 'enum {HL_NONE,HL_HEAD,HL_LEG_RT,HL_LEG_LT,HL_ARM_RT,HL_ARM_LT,HL_FOOT_RT,HL_FOOT_LT,HL_HAND_RT,HL_HAND_LT,HL_BACK};',
 'constexpr int GT_SINGLE_PLAYER=2, MAX_CLIENTS=32, CLASS_VEHICLE=11, CLASS_ATST=12, STAT_ARMOR=0, STAT_MAX_HEALTH=1;',
 'constexpr int DAMAGE_NO_ARMOR=1, DAMAGE_HALF_ABSORB=2, DAMAGE_HALF_ARMOR_REDUCTION=4;',
 'constexpr double ARMOR_PROTECTION=0.5, ARMOR_REDUCTION_FACTOR=0.5;',
 'struct gclient_t {int NPC_class;struct{int stats[2],electrifyTime;}ps;} c;',
 'struct gentity_t {gclient_t *client;struct{int number;}s;int NPC,m_pVehicle;};struct{int gametype,time;}level;',
 armor,modifier,
 'int main(){level.gametype=GT_SINGLE_PLAYER;gentity_t e{&c};c.ps.stats[STAT_MAX_HEALTH]=100;int &a=c.ps.stats[STAT_ARMOR];',
 'a=100;assert(CheckArmor(&e,15,DAMAGE_HALF_ABSORB)==15 && a==85);',
 'a=51;assert(CheckArmor(&e,15,0)==15 && a==36);a=50;assert(CheckArmor(&e,15,0)==6 && a==44);',
 'a=26;assert(CheckArmor(&e,12,0)==5 && a==21);assert(CheckArmor(&e,1,0)==0 && a==20);',
 'assert(CheckArmor(&e,7,DAMAGE_NO_ARMOR)==0 && a==20);a=3;assert(CheckArmor(&e,12,0)==3 && !a);assert(!CheckArmor(&e,12,0));',
 'a=30;c.NPC_class=CLASS_ATST;assert(CheckArmor(&e,20,0)==20 && a==10);c.NPC_class=0;',
 'a=80;c.ps.stats[STAT_MAX_HEALTH]=200;assert(CheckArmor(&e,40,0)==16 && a==64);',
 'e.NPC=1;e.s.number=MAX_CLIENTS;a=26;assert(CheckArmor(&e,12,0)==12 && a==14);',
 'e.NPC=0;e.s.number=0;level.gametype=0;a=16;assert(CheckArmor(&e,12,DAMAGE_HALF_ABSORB)==6 && a==10);',
 'assert(CheckArmor(&e,12,DAMAGE_HALF_ARMOR_REDUCTION)==10 && a==5);',
 'assert(G_CampaignBlasterDamage(20,HL_NONE)==20 && G_CampaignBlasterDamage(20,HL_HEAD)==40);',
 'assert(G_CampaignBlasterDamage(20,HL_BACK)==20 && G_CampaignBlasterDamage(20,HL_ARM_RT)==10);',
 'assert(G_CampaignBlasterDamage(20,HL_LEG_LT)==15 && G_CampaignBlasterDamage(20,HL_HAND_LT)==5);',
 'assert(G_CampaignBlasterDamage(7,HL_FOOT_RT)==2 && G_CampaignBlasterDamage(7,HL_LEG_RT)==6);',
 '}'].join('\n');
fs.writeFileSync(out,code,{flag:'wx'});
