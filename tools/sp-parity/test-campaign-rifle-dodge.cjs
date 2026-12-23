// Run node test-campaign-rifle-dodge.cjs <g_weapon.c> <fresh.cpp> and compile with assertions.
'use strict';
const fs=require('node:fs'),assert=require('node:assert/strict');
const [file,out]=process.argv.slice(2),s=fs.readFileSync(file,'latin1').replaceAll('\r','');
const a=s.indexOf('static qboolean SPW_RifleDodge('),b=s.indexOf('\n}',a);
assert(a>=0&&b>a);
assert.equal(s.split('SPW_RifleDodge( traceEnt, ent, &tr, qfalse )').length,3);
assert.equal(s.split('SPW_RifleDodge( traceEnt, ent, &tr, qtrue )').length,2);
assert.equal(s.split('G_CampaignIsAcademy() || JK2O_PROJG2COLLISION').length,4);
fs.writeFileSync(out,`#include <cassert>
typedef bool qboolean; const bool qtrue=true,qfalse=false;
enum {HL_NONE, HL_FOOT, HL_CHEST, CLASS_BOBAFETT, CLASS_REBORN, WP_SABER, MOD_UNKNOWN, MAX_QPATH=64};
struct {int time;} level;
struct client {int NPC_class,g2LastSurfaceTime,g2LastSurfaceHit;};
struct gentity_t {bool NPC,ghoul2,inuse;struct {int weapon;}s;struct client *client;};
typedef float vec3_t[3];vec3_t vec3_origin={};
struct trace_t {vec3_t endpos;};
bool academy,surface;int last=-1,lookups;
static bool G_CampaignIsAcademy(){return academy;}
static bool Jedi_DodgeEvasion(gentity_t*,gentity_t*,trace_t*,int loc){last=loc;return loc!=HL_NONE;}
static int G_GetHitLocation(gentity_t*,float*){return HL_CHEST;}
static void G_GetHitLocFromSurfName(gentity_t*,char*,int*loc,float*,float*,float*,int){*loc=HL_FOOT;}
struct api {void G2API_GetSurfaceName(bool,int hit,int model,char *dest){
 assert(hit==9&&model==0);lookups++;if(surface)dest[0]='x';
}} calls,*trap=&calls;
${s.slice(a,b+2)}
int main(){
 client c={CLASS_BOBAFETT,180,9};gentity_t target={true,true,true,{0},&c},ent={};trace_t tr={};
 auto attempt=[&](bool alt){last=-1;lookups=0;return SPW_RifleDodge(&target,&ent,&tr,alt);};
 level.time=180;academy=true;surface=true;
 for(int k=0;k<2;k++){
  c.NPC_class=CLASS_BOBAFETT;assert(attempt(k)&&last==HL_FOOT&&lookups==1);
  c.NPC_class=CLASS_REBORN;assert(attempt(k)&&last==HL_FOOT);
  c.NPC_class=0;assert(!attempt(k)&&last==-1&&!lookups);
  target.s.weapon=WP_SABER;assert(attempt(k)&&last==HL_FOOT);
  surface=false;assert(!attempt(k)&&last==-1);surface=true;
  c.g2LastSurfaceTime=179;assert(!attempt(k)&&!lookups);c.g2LastSurfaceTime=180;
  target.ghoul2=false;assert(!attempt(k)&&!lookups);target.ghoul2=true;
  c.g2LastSurfaceHit=-1;assert(!attempt(k)&&!lookups);c.g2LastSurfaceHit=9;
  target.s.weapon=0;
 }
 for(int mp=0;mp<=1;mp++){
  academy=!mp;target.NPC=mp;c.NPC_class=CLASS_BOBAFETT;target.s.weapon=0;
  assert(!attempt(true)&&last==-1&&!lookups);
  assert(attempt(false)&&last==HL_CHEST&&!lookups);
  target.s.weapon=WP_SABER;
  assert(!attempt(true)&&last==HL_NONE&&!lookups);
 }
}
`,{flag:'wx'});
