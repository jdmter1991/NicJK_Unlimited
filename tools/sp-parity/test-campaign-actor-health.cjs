// Compare the actual NPC branches in Q3_SetHealth. Combat deaths and player
// deaths do not use the script-only NPC path.
'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const [game,spGame,out]=process.argv.slice(2);
function get(f){
 const t=fs.readFileSync(f,'latin1').replaceAll('\r','');
 const a=t.indexOf('static void Q3_SetHealth( int entID, int data )\n{'),b=t.indexOf('\n}',a);
 assert(a>0&&b>a);return t.slice(a,b+2);
}
const nic=get(path.join(game,'g_ICARUScb.c'));
const sp=get(path.join(spGame,'Q3_Interface.cpp'));
const src=[
 '#include <cassert>','#include <cstdio>',
 'enum{STAT_HEALTH=0,STAT_MAX_HEALTH=1,ET_NPC=3,PM_DEAD=2,TEAM_SPECTATOR=2,WL_WARNING=0,FL_GODMODE=4,MOD_FALLING=10,qtrue=1};',
 'struct client_t{struct{int stats[2];int pm_type;}ps;struct{int maxHealth;}pers;struct{int sessionTeam;}sess;int tempSpectate,respawnTime;};',
 'struct gentity_t{struct{int number,eType,shouldtarget;}s;int flags,health,maxHealth,max_health;client_t *client;void *NPC;};',
 'static gentity_t g_entities[4];static int academy,dead,scaled,stop_icarus;static struct{int time;}level={500};',
 'void G_DebugPrint(int,const char*,...){} struct IGameInterface{enum{WL_WARNING,WL_ERROR};void DebugPrint(int,const char*,...){}};',
 'IGameInterface *Quake3Game(){static IGameInterface q;return &q;}',
 'int G_CampaignIsAcademy(){return academy;}void G_ScaleNetHealth(gentity_t*){++scaled;}',
 'void player_die(gentity_t*,gentity_t*,gentity_t*,int,int){++dead;}',
 'namespace ref{',sp,'}','namespace candidate{',nic,'}',
 'int main(){ int n=0;academy=1;',
 ' for(int show=0;show<2;show++)for(int h=1;h<=201;h+=10)for(int v=-10;v<=300;v+=5){',
 '  gentity_t e={};client_t c={},a={},b={};e.NPC=&e;e.health=e.maxHealth=e.max_health=h;e.s.number=1;',
 '  e.s.shouldtarget=show;e.s.eType=ET_NPC;e.flags=FL_GODMODE;c.ps.stats[0]=c.ps.stats[1]=c.pers.maxHealth=h;',
 '  a=b=c;g_entities[1]=g_entities[2]=e;g_entities[1].client=&a;g_entities[2].client=&b;scaled=dead=0;',
 '  ref::Q3_SetHealth(1,v);candidate::Q3_SetHealth(2,v);',
 '  assert(!dead&&scaled==show);assert(a.ps.stats[0]==b.ps.stats[0]&&g_entities[1].health==g_entities[2].health);',
 '  assert(a.ps.pm_type==b.ps.pm_type&&b.ps.pm_type!=PM_DEAD&&g_entities[2].flags==FL_GODMODE);',
 '  assert(b.pers.maxHealth==g_entities[1].max_health&&b.ps.stats[1]==b.pers.maxHealth);',
 '  if(show)assert(g_entities[2].maxHealth==g_entities[1].max_health);++n;}',
 ' gentity_t &other=g_entities[3];client_t cl={};other.client=&cl;other.NPC=&other;other.s.eType=ET_NPC;',
 ' cl.ps.stats[1]=100;academy=0;candidate::Q3_SetHealth(3,500);assert(other.health==100);',
 ' candidate::Q3_SetHealth(3,0);assert(dead==1);other.NPC=nullptr;academy=1;candidate::Q3_SetHealth(3,0);assert(dead==2);',
 ' std::printf("Verified %d scripted NPC health comparisons and unchanged player and MP handling.\\n",n);}'
];
fs.writeFileSync(out,src.join('\n')+'\n',{flag:'wx'});
