// node test-campaign-supplies.cjs <g_items.c> <new.cpp>
// Compile the extracted health and shield pickup code with assertions enabled.
'use strict';
const fs=require('node:fs'),assert=require('node:assert/strict');
const [file,out]=process.argv.slice(2);
const text=fs.readFileSync(file,'latin1').replaceAll('\r','');
function fn(name){
 const i=text.search(new RegExp('^(?:static )?(?:int|qboolean) '+name+'\\s*\\(','m')),start=i,end=text.indexOf('\n}',i);
 assert(i>=0&&end>start,'missing '+name);return text.slice(start,end+2);
}
const block=text.match(/\tif \( AcademyConsumable\( ent->item \) \)\n\t\{[^{}]+\n\t\}/)?.[0];
assert.ok(block&&text.indexOf('G_UseTargets (ent, other);')<text.indexOf(block));
const code=`
#include <cassert>
#include <cstring>
#include <initializer_list>
#define Q_stricmp strcmp
typedef bool qboolean;
const bool qtrue=true,qfalse=false;
enum {STAT_HEALTH,STAT_ARMOR,STAT_MAX_HEALTH};
enum {IT_HEALTH,IT_ARMOR,IT_AMMO,IT_WEAPON,IT_HOLDABLE,RESPAWN_MEGAHEALTH,RESPAWN_HEALTH,RESPAWN_ARMOR};
enum {SVF_NOCLIENT=1,EF_NODRAW=2};
struct gitem_t {const char *classname; int quantity,giType,giTag;};
struct Client {struct {int stats[3];}ps;};
struct gentity_t {Client*client;gitem_t *item;int count,health;
 struct {int svFlags,contents;}r; struct {int eFlags;}s;
 bool freeAfterEvent;int nextthink;void (*think)();
};
struct {int integer;}g_showHealth;
int refresh;
void G_ScaleNetHealth(gentity_t*){++refresh;}
int adjustRespawnTime(int t,int,int){return t;}
bool academy;
bool G_CampaignIsAcademy(){return academy;}
${fn('AcademySupplyAmount')}
${fn('AcademyConsumable')}
${fn('Pickup_Health')}
${fn('Pickup_Armor')}
void consume(gentity_t *ent){
${block}
}
void respawn(){}
int main(){
 gitem_t large={"item_shield_lrg_instant",100,IT_ARMOR,2};
 gitem_t small={"item_shield_sm_instant",25,IT_ARMOR,1};
 gitem_t pack={"item_medpak_instant",25,IT_HEALTH,0};
 gitem_t ammo={"ammo_metallic_bolts",100,IT_AMMO,1};
 gitem_t gun={"weapon_concussion_rifle",50,IT_WEAPON,1};
 Client c={};gentity_t a={},p={};p.client=&c;g_showHealth.integer=1;
 for(int m:{75,100,150})for(int sp=0;sp<2;++sp){
  academy=sp!=0;c.ps.stats[STAT_MAX_HEALTH]=m;
  for(int v=0;v<=m;v++){
   for(auto item:{&small,&large}){
    a.item=item;c.ps.stats[STAT_ARMOR]=v;
    int amount=item==&small?25:sp?50:100,cap=(sp?1:item->giTag)*m;
    refresh=0;assert(Pickup_Armor(&a,&p)==RESPAWN_ARMOR&&refresh==1);
    assert(c.ps.stats[STAT_ARMOR]==(v+amount>cap?cap:v+amount));
   }
   for(int count:{0,7,50}){
    a.item=&pack;a.count=count;p.health=v;refresh=0;
    int amount=count?count:sp?20:25;
    assert(Pickup_Health(&a,&p)==RESPAWN_HEALTH&&refresh==1);
    assert(p.health==(v+amount>m?m:v+amount)&&p.health==c.ps.stats[STAT_HEALTH]);
   }
  }
  for(auto item:{&large,&small,&ammo,&pack,&gun}){
   a={};a.item=item;a.nextthink=1;a.think=respawn;a.r.contents=4;
   consume(&a);bool used=sp&&item!=&gun;
   assert(a.freeAfterEvent==used&&(!a.think)==used&&(!a.nextthink)==used&&(!a.r.contents)==used);
   assert(!!(a.r.svFlags&SVF_NOCLIENT)==used&&!!(a.s.eFlags&EF_NODRAW)==used);
  }
  assert(!AcademyConsumable(nullptr));
 }
}
`;
fs.writeFileSync(out,code,{flag:'wx'});
