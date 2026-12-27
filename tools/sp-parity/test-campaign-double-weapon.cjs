// Compile the actual JA double equipment rule. Exercise the spawn and
// later think paths with a co-op player, a missing player and script overrides.
'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const [game,out]=process.argv.slice(2);
const read=f=>fs.readFileSync(path.join(game,f),'latin1').replaceAll('\r','');
const spawn=read('NPC_spawn.c'),active=read('g_active.c'),icarus=read('g_ICARUScb.c');
const start=spawn.indexOf('void NPC_CampaignMatchWeapon( gentity_t *ent, qboolean spawning )\n{');
const end=spawn.indexOf('\n}',start);
assert(start>0&&end>start);
assert(spawn.includes('ent->NPC_type, G_CampaignIsAcademy() ? "player" : "kyle"'));
const begin=spawn.slice(spawn.indexOf('void NPC_Begin (gentity_t *ent)'));
assert(begin.indexOf('NPC_CampaignMatchWeapon( ent, qtrue );')>begin.indexOf('G_ActivateBehavior( ent, BSET_SPAWN )'));
assert(active.includes('NPC_CampaignMatchWeapon( ent, qfalse );'));
assert(icarus.includes('ent->NPC->aiFlags &= ~NPCAI_MATCHPLAYERWEAPON;'));
const before=[
 '#include <cassert>','#include <cstdio>',
 'using qboolean=int;enum{qfalse,qtrue,CLASS_PLAYER=8,CLASS_KYLE=9,MAX_SABERS=2,NPCAI_MATCHPLAYERWEAPON=16,SS_NONE=0,SS_NUM_SABER_STYLES=8,STAT_WEAPONS=1,WP_NONE=0,WP_SABER=3,WP_BRYAR_PISTOL=4,WP_CONCUSSION=15,WEAPON_READY=2};',
 'struct saberInfo_t{int numBlades;struct{int active;float length;}blade[4];};',
 'struct playerState_t{int weapon,weaponstate,stats[2],ammo[24],saberHolstered,saberEntityNum;struct{int saberAnimLevel,saberAnimLevelBase,saberDrawAnimLevel;}fd;};',
 'struct gclient_t{playerState_t ps;int NPC_class,saberStoredIndex;saberInfo_t saber[2];};',
 'struct npc_t{int aiFlags;};struct gentity_t{gclient_t *client;npc_t *NPC;int inuse;struct{int weapon;}s;};',
 'static gentity_t g_entities[3];static struct{int maxclients;}level={3};',
 'static struct{int ammoIndex;}weaponData[24];static int g_inCamera,academy,player,changes,blades;',
 'int G_CampaignIsAcademy(){return academy;} int G_CampaignScriptPlayer(){return player;}',
 'void ChangeWeapon(gentity_t *e,int w){++changes;e->client->ps.weapon=w;}',
 'void WP_SaberInitBladeData(gentity_t *e){++blades;e->client->ps.saberEntityNum=72;}'
];
const test=[
 'int main(){ int cases=0; for(int i=0;i<512;i++)for(int w=0;w<20;w++){',
 '  gclient_t source={},actor={}; gentity_t e={}; npc_t npc={}; changes=blades=0;',
 '  e.client=&actor;e.NPC=&npc;actor.NPC_class=(i&1)?CLASS_PLAYER:CLASS_KYLE;',
 '  npc.aiFlags=(i&2)?NPCAI_MATCHPLAYERWEAPON:0;academy=!!(i&4);g_inCamera=!!(i&8);',
 '  const int spawn=!!(i&16);player=(i&32)?2:-1;source.ps.weapon=w;source.ps.fd.saberAnimLevel=2;',
 '  g_entities[2].inuse=!!(i&64);g_entities[2].client=(i&128)?&source:nullptr;',
 '  actor.saberStoredIndex=(i&256)?99:0;actor.ps.weapon=5;source.ps.saberHolstered=i%3;',
 '  for(int s=0;s<2;s++){actor.saber[s].numBlades=3;source.saber[s].numBlades=2;',
 '   source.saber[s].blade[0]={1,39.0f};source.saber[s].blade[1]={0,2.0f};}',
 '  const bool apply=(i&7)==7 && (spawn||!g_inCamera) && (i&224)==224 && w>0 && w!=5;',
 '  const int expected=apply?((w>15||w<3)?4:w):5;weaponData[expected].ammoIndex=expected;',
 '  NPC_CampaignMatchWeapon(&e,spawn);assert(actor.ps.weapon==expected&&changes==int(apply));',
 '  if(apply){assert(actor.ps.stats[STAT_WEAPONS]==(1<<expected)&&actor.ps.ammo[expected]==999);',
 '    assert(actor.ps.weaponstate==WEAPON_READY&&e.s.weapon==expected);}',
 '  assert(blades==int(expected==3&&!(i&256)));',
 '  if(expected==3){assert(actor.ps.fd.saberAnimLevel==2&&actor.ps.saberHolstered==source.ps.saberHolstered);',
 '    assert(actor.saber[1].blade[0].active&&actor.saber[1].blade[0].length==39);',
 '    assert(!actor.saber[0].blade[1].active&&actor.saber[0].blade[1].length==2&&actor.saber[0].blade[2].length==0);}',
 '  NPC_CampaignMatchWeapon(&e,spawn);assert(changes==int(apply));',
 '  npc.aiFlags=0;actor.ps.weapon=WP_NONE;NPC_CampaignMatchWeapon(&e,1);assert(actor.ps.weapon==WP_NONE);',
 '  cases++;}std::printf("Verified %d cinematic weapon cases.\\n",cases);}'
];
fs.writeFileSync(out,[...before,spawn.slice(start,end+2),...test].join('\n'),{flag:'wx'});
