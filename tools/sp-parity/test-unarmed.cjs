// Pass a checkout and a fresh .cpp path. Compile with assertions enabled.
// Use the actual spawn, checkpoint selection and movement branches from that checkout.
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const [root,out]=process.argv.slice(2);
const file=n=>fs.readFileSync(path.join(root,'codemp/game',n+'.c'),'latin1').replaceAll('\r','');
const ca=file('g_campaign'),cl=file('g_client'),pm=file('bg_pmove');
function part(text,begin,end,include=0){
 const i=text.indexOf(begin),j=text.indexOf(end,i);
 assert(i>=0&&j>i,begin);return text.slice(i,j+include);
}
const fn=(code,start)=>part(code,start,'\n}',2);
const spawn=fn(ca,'void G_CampaignClientSpawn( gentity_t *ent, gentity_t *spawnPoint ) {');
const fallback=part(cl,'if (level.gametype != GT_SINGLE_PLAYER && client->ps.weapon <= WP_NONE)','\n\t\t\t}',5);
const drop=part(pm,'// change weapon if time\n\tif ( pm->ps->weaponstate == WEAPON_DROPPING )','if ( pm->ps->weaponstate == WEAPON_RAISING )');
assert(pm.lastIndexOf('PM_BeginWeaponChange( pm->cmd.weapon );',pm.indexOf(drop))>pm.indexOf('static void PM_Weapon( void )\n{'));
const landing=part(pm,'if (!PM_CampaignNPCHold( pm->ps->torsoTimer ) &&\n\t\t!(pm->gametype','\n\t{');
const stance=part(pm,'// Match the unarmed player in prediction','#ifdef _GAME');
const code=[
 '#include <cassert>',
 'constexpr int GT_SINGLE_PLAYER=2, MAX_CLIENTS=2, WEAPON_READY=0, WEAPON_DROPPING=1, SVF_BOT=1, CAMPAIGN_SNAP_DELAY=100, SETANIM_TORSO=1, SETANIM_FLAG_NORMAL=0;',
 'enum { WP_NONE, WP_STUN_BATON, WP_MELEE, WP_SABER, WP_BRYAR_PISTOL, WP_BLASTER, WP_NUM_PLAYER_WEAPONS, WP_NUM_WEAPONS };',
 'enum { STAT_HEALTH, STAT_MAX_HEALTH, STAT_ARMOR, STAT_WEAPONS, STAT_HOLDABLE_ITEMS, STAT_HOLDABLE_ITEM };',
 'struct Player { int stats[6],weapon,weaponstate,clientNum,torsoAnim,legsAnim,torsoTimer,m_iVehicleNum;struct{int forcePower,forcePowerMax;}fd; };',
 'struct gclient_t { Player ps;struct{int localClient;}pers; } c;',
 'struct gentity_t { gclient_t *client;int health,spawnflags;struct{int svFlags;}r; } g_entities[3];',
 'struct Loadout {bool valid;int weapons,weapon;} campaignArrival[2],campaignSnap[2];',
 'int campaignSnapTime[2],changes,advanced,landed,posed;struct {int gametype,time;} level;',
 'struct Move { int gametype;Player *ps; } move,*pm=&move;',
 fn(ca,'static int Campaign_HeldWeapon( int weapons, int wanted ) {'),
 'void Campaign_Apply(gentity_t *e,const Loadout *l){Player &p=e->client->ps;',
 part(ca,'client->ps.stats[STAT_WEAPONS] = l->weapons;', 'client->ps.stats[STAT_HOLDABLE_ITEMS]').replaceAll('client->ps.','p.'),
 '}',
 'void Campaign_Capture(gentity_t *e,Loadout *l){const gclient_t *client=e->client;l->valid=true;',
 part(ca,'l->weapons = client->ps.stats[STAT_WEAPONS];','l->weapon = client->ps.weapon;', 'l->weapon = client->ps.weapon;'.length),'}',
 'void Campaign_LogLoadout(const char*,int,Loadout*,int){}void Campaign_PublishEntry(Loadout*){}',
 'bool campaignAcademy;struct{int integer;}sv_cheats;void Campaign_DevPowers(gclient_t*){assert(false);}',
 spawn,
 'void afterSpawn(gclient_t *client){',fallback,'}',
 'bool PM_CampaignNPCHold(int){return false;}bool PM_IsRocketTrooper(){return false;}',
 'void PM_FinishWeaponChange(){changes++;} void PM_SetAnim(int,int anim,int){posed++;pm->ps->torsoAnim=anim;}',
 'void weapon(){',drop,'advanced++;}',
 'void pose(){',landing,'landed++;',stance,'}',
 'int main(){',
 'auto &e=g_entities[0];e.client=&c;gentity_t start{};Player &p=c.ps;move.ps=&p;move.gametype=level.gametype=GT_SINGLE_PLAYER;',
 'p.stats[STAT_MAX_HEALTH]=100;p.weaponstate=WEAPON_DROPPING;start.spawnflags=64;G_CampaignClientSpawn(&e,&start);afterSpawn(&c);',
 'assert(p.weapon==WP_NONE && p.stats[STAT_WEAPONS]==(1<<WP_NONE) && p.weaponstate==WEAPON_READY);',
 'p.weapon=WP_MELEE;p.stats[STAT_WEAPONS]=1<<WP_MELEE;G_CampaignClientSpawn(&e,&start);afterSpawn(&c);assert(p.weapon==WP_NONE && p.stats[STAT_WEAPONS]==1);',
 'campaignSnap[0]={};campaignArrival[0]={true,1<<WP_SABER,WP_SABER};start.spawnflags=65;G_CampaignClientSpawn(&e,&start);afterSpawn(&c);assert(p.weapon==WP_NONE && p.stats[STAT_WEAPONS]==1);',
 'p.legsAnim=7;p.torsoAnim=2;p.torsoTimer=100;pose();weapon();assert(!landed && !posed && !advanced && p.torsoAnim==2);',
 'p.torsoTimer=0;pose();assert(!landed && posed==1 && p.torsoAnim==7);p.torsoAnim=1;p.m_iVehicleNum=1;pose();assert(posed==1);p.m_iVehicleNum=0;',
 'p.stats[STAT_HEALTH]=0;pose();assert(posed==1);p.stats[STAT_HEALTH]=100;',
 'p.weaponstate=WEAPON_DROPPING;weapon();pose();assert(changes==1 && !advanced && posed==1);p.weaponstate=WEAPON_READY;',
 'p.weapon=WP_BLASTER;weapon();pose();assert(advanced==1 && landed==1 && posed==1);',
 'campaignSnap[0]={};start.spawnflags=1;G_CampaignClientSpawn(&e,&start);assert(p.weapon==WP_SABER);',
 'campaignSnap[0]={};campaignArrival[0]={};start.spawnflags=32;G_CampaignClientSpawn(&e,&start);assert(p.weapon==WP_STUN_BATON);',
 'p.clientNum=MAX_CLIENTS;p.weapon=WP_NONE;weapon();pose();assert(advanced==2 && landed==2 && posed==1);',
 'p.clientNum=0;move.gametype=level.gametype=0;weapon();pose();assert(advanced==3 && landed==3 && posed==1);',
 'start.spawnflags=64;G_CampaignClientSpawn(&e,&start);afterSpawn(&c);assert(p.weapon==WP_BRYAR_PISTOL);',
 '}'
].join('\n');
fs.writeFileSync(out,code,{flag:'wx'});
