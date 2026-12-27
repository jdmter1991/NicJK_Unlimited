// node test-campaign-allegiance.cjs <game source directory> <fresh.cpp>
'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const [base,out]=process.argv.slice(2);
function read(file){return fs.readFileSync(path.join(base,file),'latin1').replaceAll('\r','');}
function body(text,start){
 const a=text.indexOf(start),b=text.indexOf('\n}',a);assert(a>0&&b>a,start);return text.slice(a,b+2);
}
const game=read('g_campaign.c'),client=read('g_client.c'),spawn=read('NPC_spawn.c');
assert(client.includes('if ( level.gametype == GT_SINGLE_PLAYER ) G_CampaignUpdateAllegiance( ent );'));
assert(client.includes('g_saberDarkSideSaberColor.integer && G_CampaignDarkSide()'));
assert(game.includes('id == CAMPAIGN_LIGHTSIDE_OBJ && setObj == CAMPAIGN_SET_OBJ_FAILED'));
assert(game.includes('G_CampaignUpdateAllegiance( player );'));
assert(spawn.includes('G_CampaignIsAcademy() && ent->client->NPC_class == CLASS_KYLE'));
const begin=spawn.indexOf('if ( ent->client->NPC_class == (G_CampaignIsAcademy() ? CLASS_PLAYER : CLASS_KYLE)');
const end=spawn.indexOf('\n\t\tbreak;',begin);assert(begin>0&&end>begin);
const fixture=`#include <cassert>
#include <cstddef>
using qboolean=int;
enum {qtrue=1,qfalse=0,TEAM_FREE=0,TEAM_BLUE,TEAM_RED,TEAM_SPECTATOR,GT_SINGLE_PLAYER,GT_TEAM,ET_NPC,FL_NOTARGET=1,MAX_CLIENTS=4};
enum {NPCTEAM_FREE,NPCTEAM_ENEMY,NPCTEAM_PLAYER,NPCTEAM_NEUTRAL};
enum {CLASS_PLAYER,CLASS_KYLE,CLASS_VEHICLE,CLASS_WAMPA,CLASS_RANCOR,CLASS_JEDI};
enum {CAMPAIGN_LIGHTSIDE_OBJ=0,CAMPAIGN_OBJ_STAT_FAILED=2,BS_CINEMATIC,BS_FOLLOW_LEADER,SFB_CINEMATIC=32};
struct gentity_t;
struct gclient_t {int playerTeam,enemyTeam,NPC_class,tempSpectate;struct {int sessionTeam;} sess;gentity_t *leader;};
struct npc_t {int defaultBehavior;};
struct gentity_t {gclient_t *client;npc_t *NPC;int health,inuse,flags,alliedTeam;struct {int number,eType,teamowner;} s;gentity_t *enemy;int spawnflags;};
static gentity_t g_entities[8];
static struct {int status[1];} campaignUI;
static struct {int maxclients,time,gametype;} level={MAX_CLIENTS,100,GT_SINGLE_PLAYER};
static struct {gentity_t *NPC;} NPCS;
static int leaderId=2;static bool campaignAcademy;
static bool G_CampaignIsAcademy(){return campaignAcademy;}
static int G_CampaignScriptPlayer(){return leaderId;}
`+body(game,'qboolean G_CampaignDarkSide( void )')+'\n'+body(game,'void G_CampaignUpdateAllegiance( gentity_t *ent )')+'\n'+body(read('NPC_utils.c'),'qboolean NPC_ValidEnemy( gentity_t *ent )')+
'\nstatic void assign(gentity_t *ent){'+spawn.slice(begin,end)+'}\n'+`
int main(){
 gclient_t ally={NPCTEAM_PLAYER,NPCTEAM_ENEMY,CLASS_KYLE},cl={NPCTEAM_PLAYER,NPCTEAM_ENEMY};
 npc_t ai={};
 auto &self=g_entities[6];self.client=&ally;self.NPC=&ai;self.s.number=6;NPCS.NPC=&self;
 auto &p=g_entities[2];p.client=&cl;p.s.number=2;p.health=100;p.inuse=1;
 campaignUI.status[0]=2;G_CampaignUpdateAllegiance(&p);
 assert(!G_CampaignDarkSide()&&!NPC_ValidEnemy(&p));assign(&self);assert(ai.defaultBehavior==BS_CINEMATIC);
 campaignAcademy=true;
 for(int status=0;status<2;status++){
  campaignUI.status[0]=status;G_CampaignUpdateAllegiance(&p);
  assert(!NPC_ValidEnemy(&p)&&cl.playerTeam==NPCTEAM_PLAYER&&cl.enemyTeam==NPCTEAM_ENEMY);
  ally.playerTeam=NPCTEAM_ENEMY;ally.enemyTeam=NPCTEAM_PLAYER;assert(NPC_ValidEnemy(&p));
  ally.playerTeam=NPCTEAM_PLAYER;ally.enemyTeam=NPCTEAM_ENEMY;
 }
 campaignUI.status[0]=2;cl.sess.sessionTeam=TEAM_SPECTATOR;G_CampaignUpdateAllegiance(&p);
 assert(cl.playerTeam==NPCTEAM_PLAYER&&!NPC_ValidEnemy(&p));cl.sess.sessionTeam=TEAM_FREE;
 G_CampaignUpdateAllegiance(&p);assert(NPC_ValidEnemy(&p)&&cl.playerTeam==NPCTEAM_FREE&&cl.enemyTeam==NPCTEAM_FREE);
 for(int team=0;team<=3;++team){ally.playerTeam=team;assert(NPC_ValidEnemy(&p));}
 p.health=0;assert(!NPC_ValidEnemy(&p));p.health=100;p.flags=FL_NOTARGET;assert(!NPC_ValidEnemy(&p));p.flags=0;
 cl.tempSpectate=level.time;assert(!NPC_ValidEnemy(&p));cl.tempSpectate=0;
 ally.playerTeam=NPCTEAM_PLAYER;G_CampaignUpdateAllegiance(&self);assert(ally.playerTeam==NPCTEAM_PLAYER);
 assign(&self);assert(ai.defaultBehavior==BS_FOLLOW_LEADER&&ally.leader==&p);
 leaderId=-1;assign(&self);assert(ally.leader==g_entities);
 self.spawnflags=SFB_CINEMATIC;assign(&self);assert(ai.defaultBehavior==BS_CINEMATIC);self.spawnflags=0;
 ally.NPC_class=CLASS_PLAYER;assign(&self);assert(ai.defaultBehavior==BS_CINEMATIC);
 ally.NPC_class=CLASS_VEHICLE;assign(&self);assert(ai.defaultBehavior==BS_CINEMATIC);
}
`;
fs.writeFileSync(out,fixture,{flag:'wx'});
