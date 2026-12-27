// Run from a compiler environment, for example Developer PowerShell for VS.
// node run-checkpoint-checks.cjs <checkout> <fresh-output-directory> [cl|c++|clang++] [SP game source directory]
'use strict';
const fs=require('node:fs'),path=require('node:path'),cp=require('node:child_process');
const [src,scratch,compiler=process.platform==='win32'?'cl.exe':'c++']=process.argv.slice(2);
if(!src||!scratch)throw Error('Provide a NicJK checkout and a new scratch directory');
const root=path.resolve(src),out=path.resolve(scratch);
const game=path.join(root,'codemp/game'),client=path.join(root,'codemp/cgame');
const g=name=>path.join(game,name),c=name=>path.join(client,name);
const msvc=/^(?:cl|clang-cl)(?:\.exe)?$/i.test(path.basename(compiler));
const tests=[
 ['jump-sense',g('NPC.c')],['corners',g('NPC_move.c')],['steer',g('NPC_move.c')],
 ['follow',g('g_camera.c'),c('cg_camera.c')],['roff-clock',g('g_camera.c')],['autodefense',g('w_saber.c')],
 ['first-style',g('g_campaign.c')],['allegiance',game],['saber-camera',g('w_saber.c')],['cast-order',game],
 ['heal',root],['heal-fx',c('cg_players.c')],['protect',game],['rifle',root],
 ['breakables',g('g_combat.c')],['gestures',game],['lightning',game],
 ['supplies',g('g_items.c')],['saber-rate',g('w_saber.c')],['custom-hilt',g('g_campaign.c'),c('cg_campaignui.c'),g('bg_campaign_save.h')],
 ['saber',root],['droid',g('w_saber.c')],
 ['ammo',game],['tier',root],['step',g('NPC_move.c')],['rifle-dodge',g('g_weapon.c')],
 ['stream',g('g_ICARUScb.c')],['voice-wait',g('g_ICARUScb.c')],
 ['landing',game],['movie',client],['sweep',g('w_saber.c')],['double-style',g('NPC_stats.c')],
 ['queued-input',root],['blade-time',c('cg_players.c')],['double-weapon',game],['sound',game]
];
if(process.argv[5])tests.push(['air',g('bg_pmove.c'),path.resolve(process.argv[5],'bg_pmove.cpp')],
 ['spawns',g('NPC_spawn.c'),path.resolve(process.argv[5],'NPC_spawn.cpp')],
 ['shake',client,path.resolve(process.argv[5])],['actor-health',game,path.resolve(process.argv[5])]);
fs.mkdirSync(out);
function run(command,args){
 const r=cp.spawnSync(command,args,{cwd:out,windowsHide:true,stdio:'inherit'});
 if(r.error)throw r.error;
 if(r.status!==0)throw Error(path.basename(command)+' failed on '+path.basename(args.at(-1)||command)+' ('+(r.status??r.signal)+')');
}
for(const [id,...args] of tests){
 const srcFile='check-'+id+'.cpp',exe='check-'+id+(process.platform==='win32'?'.exe':'');
 run(process.execPath,[path.join(__dirname,'test-campaign-'+id+'.cjs'),...args,path.join(out,srcFile)]);
 run(compiler,msvc?['/nologo','/EHsc','/std:c++17','/UNDEBUG','/Fe:'+exe,srcFile]:['-std=c++17','-UNDEBUG','-o',exe,srcFile]);
 run(path.join(out,exe),[]);
 console.log('Passed '+id);
}
for(const script of ['test-signal-waits.cjs','test-campaign-credits.cjs','test-mission-route.cjs','test-skips.cjs','test-camera-cut-frames.cjs','test-nav.cjs',
 'test-students.cjs','test-idle-loops.cjs','test-client-exits.cjs','test-speed-movies.cjs','test-movie-clock.cjs','test-pair-assets.cjs',
 'test-replay-actors.cjs','test-actor-cues.cjs','test-pose-windows.cjs','test-crane.cjs','test-script-diagnostics.cjs'])
 run(process.execPath,[path.join(__dirname,script)]);
console.log('Passed '+tests.length+' campaign checks');
