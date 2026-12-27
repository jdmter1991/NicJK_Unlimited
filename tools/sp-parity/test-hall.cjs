const fs=require('fs'),assert=require('node:assert/strict')
const text=fs.readFileSync(process.argv[2],'latin1').replace(/\r\n/g,'\n')
const a=text.indexOf('static qboolean ST_CampaignFiringPosition('),b=text.indexOf('\n}',a)
assert(a>0&&b>a)
assert.equal(text.split('ST_CampaignFiringPosition(').length,4)
assert(text.includes('else if ( !cpFlags && ST_CampaignFiringPosition( NPCS.NPC ) )'))
const header='#include <cassert>\n#include <cstdio>\nenum {GT_SINGLE_PLAYER=5, WP_BLASTER=5}; typedef int qboolean; struct {int gametype;} level; struct C {struct {int weapon;} ps;}; struct gentity_t {gentity_t *enemy; C *client; void *NPC; int health; struct {int currentOrigin;}r;}; int DistanceSquared(int a,int b){return (a-b)*(a-b);} bool visible;bool NPC_ClearLOS4(gentity_t*){return visible;}\n'
fs.writeFileSync(process.argv[3],header+text.slice(a,b+2)+'\n'+String.raw`
int main(){
 C client={};gentity_t actor={},enemy={};actor.client=&client;
 for(int k=0;k<128;k++){
  level.gametype=k&1?GT_SINGLE_PLAYER:0;client.ps.weapon=k&2?WP_BLASTER:1;
  actor.enemy=k&4?&enemy:nullptr;enemy.NPC=k&8?&actor:nullptr;
  enemy.health=k&16?1:0;enemy.r.currentOrigin=k&32?128:127;visible=(k&64)!=0;
  assert(bool(ST_CampaignFiringPosition(&actor))==(k==127));
 }
 puts("128 firing-position guard cases passed");
}
`)
