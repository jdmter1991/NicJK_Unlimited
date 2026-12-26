// Check the local campaign's queued movement against the engine pause gate.
'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const [root,out]=process.argv.slice(2);
const read=name=>fs.readFileSync(path.join(root,'codemp/server',name),'latin1').replaceAll('\r','');
const server=read('sv_main.cpp'),client=process.argv[4]?fs.readFileSync(process.argv[4],'latin1').replaceAll('\r',''):read('sv_client.cpp');
const i=server.indexOf('qboolean SV_CheckPaused( void ) {'),j=server.indexOf('\n}',i);
const start=client.indexOf('void SV_ClientThink (client_t *cl, usercmd_t *cmd) {');
const end=client.indexOf('\n}',start),think=client.slice(start,end+2);
const guard=think.lastIndexOf('#ifndef DEDICATED'),call=think.indexOf('GVM_ClientThink(');
assert(i>=0&&j>i&&start>0&&guard>think.lastIndexOf('cl->lastUsercmd = *cmd;')&&guard<call&&call>0);
const src=[
 '#include <cassert>','#include <cstdio>','#include <cstring>',
 'using qboolean=int;enum{qfalse,qtrue,NA_LOOPBACK,NA_BOT,NA_IP,CS_CONNECTED,CS_ACTIVE,GT_SINGLE_PLAYER,GT_FFA};',
 'struct client_t{int state;struct{struct{int type;}remoteAddress;}netchan;};',
 'struct{client_t clients[3];}svs;',
 'struct cvar_t{int integer;};cvar_t variables[4]={{0},{0},{3},{0}};',
 'auto cl_paused=variables;auto sv_paused=variables+1;auto sv_maxclients=variables+2;auto sv_gametype=variables+3;',
 'void Cvar_Set(const char*k,const char*v){assert(!std::strcmp(k,"sv_paused"));sv_paused->integer=v[0]-48;}',
 server.slice(i,j+2),
 'static int commands;',
 'static void move(client_t *cl){',
 think.slice(guard,call),
 ' ++commands;',
 '}',
 'int main(){ int n=0;',
 ' for(int paused=0;paused<2;paused++)for(int previous=0;previous<2;previous++)',
 ' for(int mode=0;mode<2;mode++)for(int remote=0;remote<2;remote++)for(int guest=0;guest<3;guest++){',
 '   auto c=svs.clients;c[0].state=CS_ACTIVE;c[0].netchan.remoteAddress.type=remote?NA_IP:NA_LOOPBACK;',
 '   c[1].state=guest?CS_CONNECTED:0;c[1].netchan.remoteAddress.type=guest==1?NA_BOT:NA_IP;',
 '   cl_paused->integer=paused;sv_paused->integer=previous;sv_gametype->integer=mode?GT_SINGLE_PLAYER:GT_FFA;',
 '   commands=0;move(c);bool blocked=paused&&mode&&!remote&&guest<2;',
 '   assert(commands==int(!blocked));if(blocked)assert(sv_paused->integer==1);',
 '   cl_paused->integer=0;move(c);assert(commands==1+int(!blocked));n++;',
 ' }',
 ' std::printf("Verified %d queued input and resume cases.\\n",n);',
 '}'
].join('\n');
fs.writeFileSync(out,src+'\n');
