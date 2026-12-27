// Pass the run roots for Starpad -> Streets, then Trial -> Hideout (one per profile).
const fs=require('node:fs'),path=require('node:path'),zlib=require('node:zlib'),assert=require('node:assert/strict');
function load(dir){
 const d=path.join(dir,'nic');
 const a=fs.readFileSync(path.join(d,'attempts.jsonl'),'utf8').trim().split(/\r?\n/).map(x=>JSON.parse(x));
 const log=fs.readdirSync(d).filter(x=>x.endsWith('.gz')).map(x=>zlib.gunzipSync(fs.readFileSync(path.join(d,x))).toString('latin1')).join('\n');
 assert.doesNotMatch(log,/ROFF System Error|missing sound sets!|Bad player movement angle/);
 assert(a.every(x=>x.loaded&&x.profile&&x.skill===1));
 const doubles=log.match(/CAMPDOUBLE .*/g)||[];
 assert(doubles.length&&doubles.every(x=>x.includes('model=nicsithsidious_vanilla skin=default saber=saber_sidious_hd')));
 return {a,log};
}
const [transition,...profiles]=process.argv.slice(2);
const {a,log}=load(transition);
assert.deepEqual(a.map(x=>x.map),['ns_starpad','ns_streets']);
assert.equal(a[0].status,'route-end');
assert.equal(a[0].goals,2);
assert.deepEqual([...log.matchAll(/QA_SITE (\d+);/g)].map(x=>+x[1]),[22,23,19]);
console.log('Starpad and Streets loads and motion cleanup passed. Gameplay outcome',a[1].status);
assert(profiles.length>0);
for(const run of profiles){
 const {a,log}=load(run);
 assert.deepEqual(a.map(x=>x.map),['yavin_trial','ns_hideout']);
 assert.equal(a[0].exit,'ns_streets');
 assert(log.match(/SPEED_EXIT maps\/yavin_trial.bsp (\d+) ns_streets/)?.[1]===log.match(/cinematic13_kyle\(\d+\): camera\( DISABLE \); \[(\d+)\]/)?.[1]);
 const sites=[...log.matchAll(/QA_SITE (\d+);/g)].map(x=>+x[1]);
 assert.deepEqual(sites.slice(0,3),[18,25,26]);
 assert.deepEqual(sites.slice(3),sites.includes(24)?[24]:[]);
 assert.deepEqual([a[1].starts,a[1].stops,a[1].goals,a[1].status],[sites.length-1,sites.length-1,4,'route-end']);
 if(sites.includes(24))assert.match(log,/run_open_jail.*SET_OBJECTIVE_SUCCEEDED.*NS_HIDEOUT_OBJ2/);
 console.log(run,'Jail opening',sites.includes(24)?'observed':'unverified');
 for(const name of ['cinematic13_luke','cinematic_lando']){
  const cue=log.match(new RegExp(name+'\\((\\d+)\\): set\\( "SET_ANIM_BOTH", "BOTH_TALKGESTURE1"'));
  assert(cue,name);
  assert(new RegExp('CAMPFRAME \\d+ '+cue[1]+' BOTH_(TALK1|TALKGESTURE1) ').test(log.slice(cue.index)),name+' has no rendered talking pose');
 }
 console.log(run,'Trial exit and both Hideout camera releases passed.');
}
