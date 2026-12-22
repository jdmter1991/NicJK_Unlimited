// Pass OpenJK NPC_spawn.cpp, NicJK NPC_spawn.c and a scratch .cpp output path.
// Compile and run the generated C++ on Windows using cl /EHsc.
const fs=require('fs'),assert=require('node:assert/strict');
const [ref,nic,out]=process.argv.slice(2);
function extract(file) {
 const text=fs.readFileSync(file,'latin1');
 const start=text.search(/if \( ent->health \)\s*\/\/ Was health supplied in map/);
 const end=text.indexOf('client->ps.stats[STAT_MAX_HEALTH] = 100;',start);
 assert(start>=0&&end>start&&end-start<3000);
 return text.slice(start,text.indexOf('}',end)+1);
}
const source=`#include <cstdio>
#include <cmath>
#include <cstring>
#define Q_stricmp _stricmp
enum { STAT_MAX_HEALTH, CLASS_REBORN, CLASS_SHADOWTROOPER, CLASS_JEDI, GT_SINGLE_PLAYER };
struct Client {int NPC_class; struct {int maxHealth;} pers; struct {int stats[1];} ps;};
struct NPC {struct {int health;} stats;};
struct Entity {int health,max_health; const char *NPC_type; NPC *NPCdata; Client *client;};
#define NPC NPCdata
struct Skill {int integer; float value;} g_npcspskill, *g_spskill=&g_npcspskill;
struct {int gametype;} level;
int reference(Entity *ent,Client *client){
`+extract(ref)+`
 return client->pers.maxHealth;
}
int candidate(Entity *ent,Client *client){
`+extract(nic)+`
 return client->pers.maxHealth;
}
#undef NPC
int main(){
 int checks=0;
 const char *names[]={"Alora_Dual","alora_boss","TAVION_SCEPTER","tavion_sith_sword","kyle_boss","alora","rodian"};
 int bases[]={0,101,250,300,400,500};
 for(auto name:names)for(int base:bases)for(int c=0;c<=3;c++)for(int k=0;k<=2;k++)
 for(int mp=0;mp<=1;mp++)for(int h=0;h<=1;h++){
  g_npcspskill={k,(float)k};level.gametype=mp?0:GT_SINGLE_PLAYER;
  Client cl={};cl.NPC_class=c;NPC data={{base}};
  Entity e={h?157:0,0,name,&data,&cl};
  int expected=reference(&e,&cl);
  if(mp)expected=h?157:base?base+(c?0:base/4*k):100;
  cl.pers.maxHealth=0;data.stats.health=base;
  int actual=candidate(&e,&cl);
  if(actual!=expected){printf("Mismatch %s %d %d %d %d %d %d %d\\n",name,base,c,k,mp,h,expected,actual);return 1;}
  checks++;
 }
 printf("%d spawn comparisons passed\\n",checks);
}
`;
fs.writeFileSync(out,source,{flag:'wx'});
