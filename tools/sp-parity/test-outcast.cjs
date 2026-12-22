// Pass one or more extracted opening logs with developer 1, g_ICARUSDebug 5,
// cg_debugAnim -2 and SPEED_FRAME sampling. Match the actor by entity number.
const fs=require('node:fs'),assert=require('node:assert/strict');
const [model,saber,...files]=process.argv.slice(2);
assert(model&&saber&&files.length,'node test-outcast.cjs model/skin saber log ...');
for(const f of files){
 const log=fs.readFileSync(f,'latin1').replace(/\^[0-9]/g,'');
 const map=log.match(/SPEED_FRAME (\w+)/)?.[1];
 const role=({kejim_post:'cinematic1_kyle',artus_mine:'cinematic4_kyle'})[map];
 assert(role,'Need a Kejim Outpost or Artus Mine capture');
 const id=log.match(new RegExp('DEBUG: '+role+'\\((\\d+)\\):','i'))?.[1];
 assert(id,'Missing cinematic double');
 const double=[...log.matchAll(/CAMPDOUBLE (\d+) \S+ model=(\S+) skin=(\S+) saber=(\S+)/g)].find(m=>m[1]===id);
 assert(double,'Missing player model trace for '+role);
 assert.equal(double[2]+'/'+double[3],model);
 assert.equal(double[4],saber);
 assert.match(log,/DEBUG: kyle\(\d+\):/i);
 assert.doesNotMatch(log,/'kyle' : invalid affect/i);
 const poses=[...log.matchAll(/CAMPFRAME (\d+) (\d+) /g)].filter(m=>m[2]===id);
 assert(poses.length>10,'No sustained double playback');
 const enable=log.match(/camera\( ENABLE \); \[(\d+)\]/);
 const disable=log.match(/camera\( DISABLE \); \[(\d+)\]/);
 assert(enable&&disable&&+disable[1]>+enable[1],'Missing camera handback');
 const frames=[...log.slice(disable.index).matchAll(/SPEED_FRAME (\w+) (\d+) (\d+) /g)].filter(m=>m[1]===map&&m[3]==='0');
 assert(frames.length>2&&frames.at(-1)[2]-frames[0][2]>10000,'Insufficient post-camera gameplay');
 console.log(f,role,id,model,saber,poses.length,'actor samples',frames.at(-1)[2]-frames[0][2],'ms of gameplay');
}
