// Run node test-campaign-ammo.cjs <dir containing bg_campaign_maps.h> <fresh.cpp>
'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const [root,out]=process.argv.slice(2);
const read=name=>fs.readFileSync(path.join(root,name),'utf8').replaceAll('\r','');
const code='#define _GAME\n'+read('bg_campaign_maps.h');
assert(code.includes('BG_ConfigureCampaignAmmo'));
fs.writeFileSync(out,`#include <cassert>
#include <cstring>
#include <cctype>
#include <cstdio>
typedef bool qboolean;const bool qtrue=true,qfalse=false;
enum {GT_FFA,GT_SINGLE_PLAYER,GT_SIEGE};
enum {AMMO_NONE,AMMO_FORCE,AMMO_BLASTER,AMMO_POWERCELL,AMMO_METAL_BOLTS,AMMO_ROCKETS,
 AMMO_EMPLACED,AMMO_THERMAL,AMMO_TRIPMINE,AMMO_DETPACK,AMMO_MAX};
struct {int max;} ammoData[AMMO_MAX];
#define ARRAY_LEN(x) (int(sizeof(x)/sizeof(x[0])))
static int Q_stricmp(const char*a,const char*b){while(*a&&tolower(*a)==tolower(*b)){a++;b++;}return tolower(*a)-tolower(*b);}
static int Q_stricmpn(const char*a,const char*b,int n){for(int i=0;i<n;++i){int d=tolower(a[i])-tolower(b[i]);if(d||!a[i])return d;}return 0;}
${code}
int main(){
 int other[]={0,100,300,300,300,25,800,10,10,10};
 const int sp[]={0,100,300,300,400,10,999,10,5,5};
 auto check=[&](const int *caps){for(int i=0;i<AMMO_MAX;i++)assert(ammoData[i].max==caps[i]);};
 for(int i=0;i<AMMO_MAX;i++)ammoData[i].max=other[i];
 assert(!BG_ConfigureCampaignAmmo(GT_SINGLE_PLAYER,"custom"));check(other);
 for(auto map:academyMaps){
  assert(BG_ConfigureCampaignAmmo(GT_SINGLE_PLAYER,map.map));check(sp);
  char raw[128];std::snprintf(raw,sizeof(raw),"maps/%s",map.map);
  assert(BG_ConfigureCampaignAmmo(GT_SINGLE_PLAYER,raw));check(sp);
 }
 for(auto map:outcastMaps){
  assert(!BG_ConfigureCampaignAmmo(GT_SINGLE_PLAYER,map.map));check(other);
  assert(BG_ConfigureCampaignAmmo(GT_SINGLE_PLAYER,"AcAdEmY5"));check(sp);
 }
 assert(!BG_ConfigureCampaignAmmo(GT_SINGLE_PLAYER,"maps/custom/academy5"));check(other);
 assert(!BG_ConfigureCampaignAmmo(GT_FFA,"maps/academy5"));check(other);
 assert(BG_ConfigureCampaignAmmo(GT_SINGLE_PLAYER,"MAPS/kor1"));check(sp);
 assert(!BG_ConfigureCampaignAmmo(GT_FFA,"academy5"));check(other);
 other[AMMO_TRIPMINE]=ammoData[AMMO_TRIPMINE].max=17;
 assert(!BG_ConfigureCampaignAmmo(GT_SIEGE,"kor2"));check(other);
 assert(BG_ConfigureCampaignAmmo(GT_SINGLE_PLAYER,"vjun3"));check(sp);
 assert(!BG_ConfigureCampaignAmmo(GT_SINGLE_PLAYER,nullptr));check(other);
}
`,{flag:'wx'});
