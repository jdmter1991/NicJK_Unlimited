// Run from a compiler environment, for example Developer PowerShell for VS.
// node run-arsenal-checks.cjs <checkout> <fresh-output-directory> [cl|c++|clang++]
'use strict';
const fs=require('node:fs'),path=require('node:path'),cp=require('node:child_process');
const [src,scratch,compiler=process.platform==='win32'?'cl.exe':'c++']=process.argv.slice(2);
if(!src||!scratch)throw Error('Provide a NicJK checkout and a new scratch directory');
const root=path.resolve(src),out=path.resolve(scratch);
const game=path.join(root,'codemp/game'),client=path.join(root,'codemp/cgame');
const g=name=>path.join(game,name),c=name=>path.join(client,name);
const msvc=/^(?:cl|clang-cl)(?:\.exe)?$/i.test(path.basename(compiler));
const tests=[
 ['heal',root],['heal-fx',c('cg_players.c')],['protect',game],['rifle',root],
 ['breakables',g('g_combat.c')],['gestures',game],['lightning',game],
 ['supplies',g('g_items.c')],['saber-rate',g('w_saber.c')],['custom-hilt',g('g_campaign.c'),c('cg_campaignui.c'),g('bg_campaign_save.h')],
 ['saber',root],['droid',g('w_saber.c')],
 ['ammo',game],['tier',root],['step',g('NPC_move.c')],['rifle-dodge',g('g_weapon.c')],
 ['stream',g('g_ICARUScb.c')],['voice-wait',g('g_ICARUScb.c')]
];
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
console.log('Passed '+tests.length+' campaign checks');
