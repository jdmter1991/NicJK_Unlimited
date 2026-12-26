// Compile an isolated copy of the exact map-spawner rule and exercise
// eligibility independently from the recorded camera timing tests.
'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const [dir,out]=process.argv.slice(2);
const source=f=>fs.readFileSync(path.join(dir,f),'latin1').replaceAll('\r','');
const src=source('NPC_spawn.c'),start=src.indexOf('qboolean NPC_AcademyCastSpawner( const char *classname )\n{');
assert(start>0);
const stop=src.indexOf('\n}',start);
assert(stop>start);
const map=source('g_spawn.c');
const index=map.indexOf('static qboolean G_AcademyMapSlot( const char *classname )\n{');
const last=map.indexOf('\n}',index);
assert(index<0||last>index);
const eligible=index<0?'NPC_AcademyCastSpawner':'G_AcademyMapSlot';
assert(map.includes('G_IsLogicalEntity(value) && (inSubBSP || !'+eligible+'(value))'));
const test=[
 '#include <cassert>','#include <cstring>',
 '#ifdef _WIN32','#define Q_stricmpn _strnicmp','#define Q_stricmp _stricmp','#else','#include <strings.h>','#define Q_stricmpn strncasecmp','#define Q_stricmp strcasecmp','#endif',
 'using qboolean=int; enum {qtrue=1,qfalse=0,SFB_CINEMATIC=32};',
 'static int academy,flags,count; static char *target;',
 'static int G_CampaignIsAcademy(){return academy;}',
 'static void G_SpawnInt(const char *k,const char *,int *v){*v=strcmp(k,"spawnflags")==0?flags:count;}',
 'static void G_SpawnString(const char *k,const char *,char **t){assert(!strcmp(k,"targetname"));*t=target;}',
 src.slice(start,stop+2),
 index<0?'':map.slice(index,last+2),
 'int main(){char name[]="spawn";const char *types[]={"npc_luke","NPC_Player","Npc_Kyle","target_scriptrunner","info_player_start"};',
 'for(int a=0;a<2;a++)for(int t=0;t<2;t++)for(int n=-1;n<=2;n++)for(int f=0;f<256;f++)for(int i=0;i<5;i++){',
 ' academy=a;target=t?name:nullptr;count=n;flags=f;',
 ' assert(NPC_AcademyCastSpawner(types[i])==(a&&!t&&n==1&&i<3&&(f&32)));',
 index<0?'':' assert(G_AcademyMapSlot(types[i])==NPC_AcademyCastSpawner(types[i]));',
 index<0?'':' assert(G_AcademyMapSlot("Info_Null")==a&&!G_AcademyMapSlot("info_notnull"));',
 '}}'
];
fs.writeFileSync(out,test.join('\n')+'\n',{flag:'wx'});
