// Run node test-campaign-step.cjs <NPC_move.c> <fresh.cpp> and compile with assertions.
'use strict';
const fs=require('node:fs'),assert=require('node:assert/strict');
const [file,out]=process.argv.slice(2),src=fs.readFileSync(file,'latin1').replaceAll('\r','');
const start=src.indexOf('static void NPC_SteerCinematicPoint('),a=src.indexOf('G_UcmdMoveForDir( self, cmd, dir );',start),b=src.indexOf('if ( speed >',a);
assert(start>0&&a>start&&b>a);
assert(src.slice(a,b).includes('G_CampaignIsAcademy()'));
assert(src.includes('if ( NPC_CinematicPointMove( NPCS.NPC ) )'));
fs.writeFileSync(out,`#include <cassert>
struct AI { int desiredSpeed; };
struct actor { AI *NPC; };
struct input { signed char forwardmove; };
static bool academy;
static bool G_CampaignIsAcademy(){return academy;}
static void G_UcmdMoveForDir(actor*,input *cmd, int dir){cmd->forwardmove=(signed char)dir;}
static int step(int dir, float speed) {
 AI state={0}; actor obj={&state}, *self=&obj;
 input movement={0},*cmd=&movement;
 ${src.slice(a,b)}
 return state.desiredSpeed;
}
int main(){
 academy=true;
 assert(step(-127,55.0f)==41);
 assert(step(-1,54.999f)==40);
 assert(step(0,55.0f)==55);
 assert(step(127,55.0f)==55);
 assert(step(-127,0.0f)==0);
 academy=false;
 assert(step(-1,55.0f)==55);
}
`,{flag:'wx'});
