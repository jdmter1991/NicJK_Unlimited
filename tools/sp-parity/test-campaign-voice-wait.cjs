// Run node test-campaign-voice-wait.cjs <g_ICARUScb.c> <fresh.cpp> and compile with assertions.
'use strict';
const fs=require('node:fs'),assert=require('node:assert/strict');
const [file,out]=process.argv.slice(2),s=fs.readFileSync(file,'latin1').replaceAll('\r','');
const a=s.indexOf('static int G_CampaignVoiceWait('),b=s.indexOf('\n}',a);
assert(a>0&&b>a);
assert(s.includes('G_CampaignVoiceWait( finalName, voiceMs, G_CampaignIsAcademy(), g_inCamera )'));
const code=`#include <cassert>
#include <cstring>
#ifdef _WIN32
#define Q_stricmp _stricmp
#else
#include <strings.h>
#define Q_stricmp strcasecmp
#endif
typedef int qboolean;
`+s.slice(a,b+2)+`
int main(){
 const char *kyle="sound/chars/kyle/18kyk016";
 assert(G_CampaignVoiceWait(kyle,7654,1,1)==7750);
 assert(G_CampaignVoiceWait(kyle,7654,1,0)==7750);
 assert(G_CampaignVoiceWait(kyle,7654,0,0)==7800);
 assert(G_CampaignVoiceWait(kyle,7654,0,1)==7750);
 assert(G_CampaignVoiceWait(kyle,50,1,0)==100);
 assert(G_CampaignVoiceWait(kyle,51,1,0)==150);
 assert(G_CampaignVoiceWait(kyle,0,1,1)==500);
 assert(G_CampaignVoiceWait("SOUND/NULL",92,1,0)==50);
 assert(G_CampaignVoiceWait("sound/null",92,0,0)==200);
 assert(G_CampaignVoiceWait("sound/null2",92,1,1)==150);
}
`;
fs.writeFileSync(out,code,{flag:'wx'});
