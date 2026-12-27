// Pass one SP and one or more NicJK directories from the trigger runner.
const fs=require('fs'),p=require('path'),z=require('zlib'),assert=require('node:assert/strict');
function opening(dir,side){
 const root=p.resolve(dir);
 if(p.basename(root)===side&&fs.existsSync(p.join(root,'attempts.jsonl'))){
  // Select the map before comparing timestamps. The server script clock
  // can continue across loads while client samples use the new map clock.
  const {recordings}=require('./replay-actors.cjs');
  const levels=recordings(p.dirname(root),side,line=>line.startsWith('SPEED_FRAME t2_rancor '))
   .filter(step=>step.rec.map==='t2_rancor');
  assert.equal(levels.length,1,'Expected one t2_rancor map in the recording');
  return levels[0].data;
 }
 const names=fs.readdirSync(dir).filter(n=>/^raw-.*\.gz$/.test(n));
 assert.equal(names.length,1,'Use a single-map t2_rancor capture');
 return z.gunzipSync(fs.readFileSync(p.join(dir,names[0]))).toString('latin1');
}
function check(dir,ref){
 const log=opening(dir,ref?'nic':'sp');
 assert.match(log,/SPEED_FRAME t2_rancor /);
 const actor=log.match(/npc_fakePlayerIntro\((\d+)\): camera\( ENABLE \); \[(\d+)\]/i);
 assert(actor,'No intro camera');
 const [,id,start]=actor;
 const end=log.match(/npc_fakePlayerIntro\((\d+)\): camera\( DISABLE \); \[(\d+)\]/i);
 assert.equal(end?.[1],id,'Opening must end on the same actor');
 const stop=+end[2];
 assert(stop-start>30000 && stop-start<33000,'Incomplete opening');
 assert.match(log,/npc_fakePlayerIntro\(\d+\): set\( "SET_ANIM_BOTH", "BOTH_CIN_1"/i);
 assert.match(log,/remove\("npc_fakePlayerIntro"\)/i);
 const frames=[...log.matchAll(/CAMPFRAME (\d+) (\d+) (.*?) pos=([-\d.,]+)/g)].filter(m=>m[2]===id&&+m[1]>=+start&&+m[1]<stop);
 assert(frames.length>30 && frames[0][1]-start<1000 && stop-frames.at(-1)[1]<1000,'Missing opening samples');
 const origin=frames[0][4].split(',').map(Number);
 const target=ref||origin;
 const err=Math.max(...frames.map(m=>Math.hypot(...m[4].split(',').map((v,i)=>v-target[i]))));
 console.log(dir,frames.length,origin,'max error',err.toFixed(3));
 assert(err<0.25,'Double moved off the reference ledge');
 if(ref)assert(frames.some(m=>m[3].includes('BOTH_CIN_1')),'No rendered cinematic animation');
 return origin;
}
const [sp,...nic]=process.argv.slice(2);
assert(sp&&nic.length,'Usage: node test-rancor-intro.cjs SP_DIR NIC_DIR ...');
const ref=check(sp);
for(const dir of nic)check(dir,ref);
