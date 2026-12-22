// Pass one SP and one or more NicJK directories from the trigger runner.
const fs=require('fs'),p=require('path'),z=require('zlib'),assert=require('node:assert/strict');
function check(dir,ref){
 const names=fs.readdirSync(dir).filter(n=>/^raw-.*\.gz$/.test(n));
 assert.equal(names.length,1,'Use a single-map t2_rancor capture');
 const log=z.gunzipSync(fs.readFileSync(p.join(dir,names[0]))).toString('latin1');
 assert.match(log,/SPEED_FRAME t2_rancor /);
 const actor=log.match(/npc_fakePlayerIntro\((\d+)\): camera\( ENABLE \); \[(\d+)\]/i);
 assert(actor,'No intro camera');
 const [,id,start]=actor;
 const stop=+log.match(/npc_fakePlayerIntro\(\d+\): camera\( DISABLE \); \[(\d+)\]/i)?.[1];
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
