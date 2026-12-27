// node test-campaign-tier.cjs <checkout or flat staging directory> <fresh.cpp>
'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const [root,out]=process.argv.slice(2);
const read=(dir,f)=>fs.readFileSync(fs.existsSync(path.join(root,f))?path.join(root,f):path.join(root,'codemp',dir,f),'latin1').replaceAll('\r','');
const game=read('game','g_campaign.c'),cg=read('cgame','cg_campaignui.c');
function fn(text,name){
 const a=text.indexOf(name+'('),b=text.indexOf('\n}',a);
 assert(a>=0&&b>a);
 return text.slice(text.lastIndexOf('static ',a),b+2);
}
assert(game.includes('!Campaign_WeaponAllowed( w - 1 )'));
assert(game.includes('!Campaign_WeaponAllowed( c )'));
assert(game.includes('campaignMenu.primaryCount = Campaign_PrimaryCount( tier, 0 )'));
assert(game.includes('campaignMenu.primaryCount = Campaign_PrimaryCount( -1, w )'));
assert(game.includes('"primaries", va( "%d", campaignMenu.primaryCount )'));
assert(cg.includes('Info_ValueForKey( cs, "primaries" )'));
assert(cg.includes('ms.page == MS_GUNS && Mission_GearAvailable( id )'));
assert(cg.includes('if ( !Mission_GearAvailable( i ) ) continue;'));
assert(cg.includes('ms.page == MS_GUNS && !Mission_GearAvailable( ms.focus )'));
const types=game.match(/static const struct \{ const char \*name; int weapon; int ammo; qboolean thrown; \} campaignWeaponChoices\[\] = \{[\s\S]*?\n\};/)[0];
const weapons=Array.from(new Set(types.match(/WP_\w+/g)));
fs.writeFileSync(out,`#include <cassert>
typedef bool qboolean;
#define qtrue true
#define qfalse false
#define ARRAY_LEN(x) (sizeof(x)/sizeof(*(x)))
enum { ${weapons.join(', ')} };
${types}
struct { int primaryCount; } ms, campaignMenu;
${fn(game,'Campaign_PrimaryCount')}
${fn(game,'Campaign_WeaponAllowed')}
${fn(cg,'Mission_GearAvailable')}
int main(){
 assert(ARRAY_LEN(campaignWeaponChoices)==11);
 for(int tier=0;tier<=2;tier++){
  int count=Campaign_PrimaryCount(tier,0);
  assert(count==4+2*tier);
  assert(Campaign_PrimaryCount(-1,tier+1)==count);
  ms.primaryCount=campaignMenu.primaryCount=count;
  for(int id=-1;id<=12;++id){
   bool ok=(id>=0&&id<count)||(id>=8&&id<=10);
   assert(Mission_GearAvailable(id)==ok);
   assert(Campaign_WeaponAllowed(id)==ok);
   if(ok)for(int delta=-4;delta<=4;delta++)if(delta==4||delta==-4||delta==1||delta==-1){
    int cur=id,steps=0;
    do { cur=(cur+11+delta)%11;assert(++steps<=11); }while(!Mission_GearAvailable(cur));
    assert(cur!=id);
   }
  }
 }
}
`,{flag:'wx'});
