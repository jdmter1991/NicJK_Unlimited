// Run the actual replay controller against short, synthetic console logs.
// No game data or process is required.
const {spawn,spawnSync}=require('node:child_process'),fs=require('node:fs'),path=require('node:path'),os=require('node:os'),assert=require('node:assert/strict');
const root=fs.mkdtempSync(path.join(os.tmpdir(),'ja-chain-'));
const driver=path.join(__dirname,'speed-drive.cjs'),pause=ms=>new Promise(r=>setTimeout(r,ms));
async function exercise(side,state){
 const game=path.join(root,side+'-'+state),out=path.join(game,side);
 fs.mkdirSync(out,{recursive:true});
 const maps=['taspir2','kor1','kor2'];
 const write=(f,data)=>fs.writeFileSync(path.join(game,f),data);
 const log=s=>fs.appendFileSync(path.join(game,'qconsole.log'),s+'\n');
 const arg=[driver,game,side,game,'5','speedrun',maps.join(',')];
 const env={...process.env,NICJK_QA_CHAIN:'1',NICJK_QA_INPUT:game,NICJK_QA_PROTECT:'',NICJK_QA_INTRO_SKIP:'',NICJK_QA_SKILL:'0',NICJK_QA_ROSH_CHOICE:state==='good'?'dark':''};
 write('route-plan.json',JSON.stringify({maps:maps.map(map=>({map}))}));
 write('trigger-plan.json','{}');write('inputs.json',JSON.stringify(Object.fromEntries(maps.map(m=>[m,[[1218,0,1,1,1,2,2,2]]]))));
 write(side==='sp'?'jagamex86_64.dll':'jampgamex86_64.dll',path.resolve(game,'inputs.txt').replaceAll('\\','/')+'\0');
 const init=spawnSync(process.execPath,[...arg,'prepare'],{env,encoding:'utf8',windowsHide:true});
 assert.equal(init.status,0,init.stderr);assert.equal(Number(init.stdout.trim()),0);
 const table=fs.readFileSync(path.join(game,'inputs.txt'),'utf8').trim().split('\n');
 const command=fs.readFileSync(path.join(game,'route.cfg'),'utf8');
 if(side==='sp'){
  assert.match(command,/set qaFollowMaps 1/);
  assert.match(command,/set qaPulse "exec run1.cfg"/);
  assert.doesNotMatch(command,/;vstr qaPulse/);
 }else assert.match(command,/set qaPulse "wait 10;exec run1.cfg;vstr qaPulse"/);
 assert.equal(table.length,6);assert.deepEqual([table[0],table[2],table[4]],maps);
 assert.equal(table[1].split(' ')[1],state==='good'?'9':'0');
 const processQA=spawn(process.execPath,[...arg,String(process.pid)],{env,windowsHide:true});
 let errors='';processQA.stderr.on('data',v=>errors+=v);
 const end=new Promise(resolve=>processQA.once('close',code=>resolve(code)));
 const timeout=setTimeout(()=>processQA.kill(),20000);
 try{
 const identity='Cvar fixedtime = "50"\nCvar timescale = "1"\nCvar model = "nicsithsidious_vanilla/default"\nCvar sex = "male"\nCvar saber1 = "saber_sidious_hd"\nCvar saber2 = "none"';
 const step=(m,j)=>['SPEED_LOAD '+m+' 50 1','SPEED_SKILL 0',identity,'SPEED_READY_'+j,'SPEED_FRAME '+m+' 100 0 0 1 4 5 6 90 75 1','SPEED_FRAME '+m+' 200 0 1 1 4 5 6 90 90 1'].join('\n');
 log('SPEED_BEGIN_0\n'+step('taspir2',0)+'\nSPEED_EXIT taspir2 1100 '+(state==='wrong'?'academy1':'kor1'));
 if(state!=='wrong')log(state==='mismatch'?'SPEED_LOAD academy1 50 1\n':step('kor1',1).split('\n')[0]);
 if(state==='good'){
  // The controller writes the next idle slot before publishing the current
  // slot. Poll its contents, since existence of run2.cfg races the rename.
  let onArrival='';
  for(let n=0;n<160&&processQA.exitCode===null;n++){
   onArrival=fs.readFileSync(path.join(game,'run1.cfg'),'utf8');
   if(onArrival.includes('SPEED_READY_1'))break;
   await pause(50);
  }
  assert.match(onArrival,/SPEED_READY_1/);
  if(side==='sp')assert.match(onArrival,/set qaPulse "exec run2.cfg"/);
  assert.doesNotMatch(onArrival,/devmap|god|^set (g_saber|saber1|g_campaign|g_spskill|model |headmodel )/mi);
  log(step('kor1',1).split('\n').slice(1).join('\n'));
  log('SPEED_EXIT kor1 1900 kor2\n'+step('kor2',2)+'\nSPEED_FRAME kor2 21200 0 1 1 4 5 6 90 90 1');
 }
 assert.equal(await end,2,errors);
 const attempts=fs.readFileSync(path.join(out,'attempts.jsonl'),'utf8').trim().split('\n').map(JSON.parse);
 assert(attempts.every(a=>a.chain));
 if(state==='good'){
  assert.deepEqual(attempts.map(a=>a.map),maps);assert.deepEqual(attempts.map(a=>a.status),['exit-trigger','exit-trigger','route-end']);
  assert(attempts.every(a=>a.profile&&a.skill===0));assert.equal(attempts[2].from,'kor1');assert.equal(attempts[1].from,'taspir2');
  assert.ok(attempts[1].arrived&&attempts[2].arrived);
 }else if(state==='wrong'){
  assert.equal(attempts.length,1);assert.equal(attempts[0].exit,'academy1');assert.equal(attempts[0].status,'mission-failed');assert.match(attempts[0].failure,/unexpected exit/);
 }else{
  assert.equal(attempts[1].status,'mission-failed');assert.match(attempts[1].failure,/unexpected arrival/);
 }
 const done=spawnSync(process.execPath,[...arg,'prepare'],{env,encoding:'utf8',windowsHide:true});
 assert.equal(done.status,0,done.stderr);assert.equal(done.stdout.trim(),'-1');
 }finally{clearTimeout(timeout);if(processQA.exitCode===null&&!processQA.killed)processQA.kill();}
}
(async()=>{for(const side of ['sp','nic'])for(const state of ['good','wrong','mismatch'])await exercise(side,state);
 console.log('Both clients: ordered transitions, incorrect exits, mismatched loads, profile and no relaunch verified.');
})().finally(()=>fs.rmSync(root,{recursive:true,force:true})).catch(e=>{console.error(e);process.exitCode=1;});
