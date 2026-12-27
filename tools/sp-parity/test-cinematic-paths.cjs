// Run after double-scan.cjs. Arguments: comparison CSV, Valley NicJK run directory.
const fs=require('node:fs'),path=require('node:path'),zlib=require('node:zlib'),assert=require('node:assert/strict');
const [csv,dir]=process.argv.slice(2);
const rows=fs.readFileSync(csv,'utf8').trim().split(/\r?\n/).map(x=>x.split(','));
const doubles=rows.filter(x=>x[0]==='t1_sour');
assert.equal(new Set(doubles.map(x=>x[1])).size,5);
for(const row of doubles){
 const [map,actor,sp,nic,first,last,spTravel,nicTravel,dt,spClosed,nicClosed]=row;
 assert(+sp>0&&+nic>0&&spClosed==='true'&&nicClosed==='true',actor);
 // Regression limits for the intro, not an assertion of frame parity.
 assert(+first<25&&+last<60,actor+' endpoint '+last);
 if(actor==='npc_fakeplayerintro2'){
  assert(+sp>85&&+nic>85&&+spTravel>400&&Math.abs(nicTravel-spTravel)<50,actor+' travel');
  console.log(map,actor,'endpoint delta',last,'travel',spTravel,nicTravel);
 }
}
const attempts=fs.readFileSync(path.join(dir,'attempts.jsonl'),'utf8').trim().split(/\r?\n/).map(x=>JSON.parse(x)).filter(x=>x.map==='valley');
assert.equal(attempts.length,1);
const [a]=attempts;
assert.equal(a.status,'exit-trigger');assert.equal(a.exit,'yavin_temple');assert.equal(a.starts,2);assert.deepEqual(a.issues,[]);
const logs=fs.readdirSync(dir).filter(x=>x.endsWith('.gz')).flatMap(f=>zlib.gunzipSync(fs.readFileSync(path.join(dir,f))).toString('latin1').replace(/^\d{4}-\d\d-\d\d \d\d:\d\d:\d\d /gm,'').replace(/\^[0-9]/g,'').split(/^SPEED_BEGIN_\d+\s*$/m));
const valley=logs.find(s=>/^SPEED_FRAME valley /m.test(s));
assert(valley);
assert.doesNotMatch(valley,/Bad player movement angle/);
const id=valley.match(/^CAMPDOUBLE (\d+) - model=nicsithsidious_vanilla skin=default saber=saber_sidious_hd\b/m)?.[1];
assert(id);
const actor=valley.split('\n').filter(l=>l.includes('cinematic10_kyle('+id+'):')).join('\n');
assert.equal((actor.match(/PLAY_ROFF", "roff\/spin_bob/g)||[]).length,3);
assert(actor.indexOf('BOTH_FORCEFOUNTAIN1_STOP')>actor.lastIndexOf('roff/spin_bob'));
assert.match(valley,/SPEED_EXIT maps\/valley.bsp \d+ yavin_temple/);
console.log('Valley selected double, three spin cues, stop cue and transition passed.');
