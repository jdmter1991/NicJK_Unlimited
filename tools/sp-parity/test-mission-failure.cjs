// Feed the real runner a complete poll, including a reload in the same chunk.
const fs=require('node:fs'),path=require('node:path'),os=require('node:os');
const {spawnSync}=require('node:child_process'),assert=require('node:assert/strict');
const root=fs.mkdtempSync(path.join(os.tmpdir(),'campaign-stop-'));
try{
 for(const [id,side,trigger,reason] of [
  ['prison','nic','DEBUG: t1111118281(147): set( "SET_MISSIONFAILED", "MISSIONFAILED_PRISONERS" ); [127625]','MISSIONFAILED_PRISONERS'],
  ['kyle','sp','DEBUG: npc_postGarbageKyle(41): set( "SET_MISSIONFAILED", "MISSIONFAILED_KYLE" ); [48550]','MISSIONFAILED_KYLE'],
  ['restart','nic','Campaign: restarting t2_rancor','campaign restart'],
  ['control','sp','DEBUG: a(1): set( "SET_OBJECTIVE_FAILED", "MISSIONFAILED_EXAMPLE" ); [500]',null]
 ]){
  const run=path.join(root,id),out=path.join(run,side),game=path.join(run,'base');
  fs.mkdirSync(out,{recursive:true});fs.mkdirSync(game);
  const write=(f,v)=>fs.writeFileSync(path.join(run,f),v);
  write('route-plan.json',JSON.stringify({maps:[{map:'t2_rancor'},{map:'vjun3'}]}));
  write('inputs.json','{"t2_rancor":[],"vjun3":[]}');
  const log=['SPEED_BEGIN_0','SPEED_READY_0','SPEED_FRAME t2_rancor 100 0 0 0 1 1 1 1 100 3',
   'DEBUG: p(1): camera( ENABLE ); [200]','DEBUG: p(1): camera( DISABLE ); [450]',trigger,
   'DEBUG: p(1): camera( ENABLE ); [600]','SPEED_EXIT t2_rancor 750 academy5',''].join('\n');
  write('base/qconsole.log',log);
  const res=spawnSync(process.execPath,[path.join(__dirname,'speed-drive.cjs'),run,side,game,'6','speedrun','t2_rancor,vjun3',String(process.pid)],{encoding:'utf8',timeout:8000,windowsHide:true,env:{...process.env,NICJK_QA_INPUT:root}});
  assert.equal(res.status,2,res.stderr);
  const attempt=JSON.parse(fs.readFileSync(path.join(out,'attempts.jsonl'),'utf8'));
  assert.equal(attempt.status,reason?'mission-failed':'exit-trigger');
  assert.equal(attempt.starts,reason?1:2);
  assert.equal(attempt.exit,reason?'':'academy5');
  assert.equal(attempt.failure??null,reason);
  assert.match(fs.readFileSync(path.join(game,'run1.cfg'),'utf8'),/\bquit\b/);
  if(reason){
   assert(attempt.issues.includes('Mission failed: '+reason));
   const raw=fs.readFileSync(path.join(out,'step-0.log'),'utf8');
   assert(raw.includes(trigger)&&!raw.includes('SPEED_EXIT'));
  }
 }
 console.log('Passed both scripted failures, the map restart fallback and a non-terminal objective.');
}finally{
 fs.rmSync(root,{recursive:true,force:true});
}
