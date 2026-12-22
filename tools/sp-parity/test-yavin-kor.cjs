// Pass audit.json from the focused paired report, including both animation profiles.
const assert=require('node:assert/strict'),fs=require('node:fs');
const {reports}=JSON.parse(fs.readFileSync(process.argv[2],'utf8'));
assert.equal(reports.length,115);
for(const [map,script,no] of [['yavin1b','yavin1/pre_rosh_puzzle#0',8],['kor1','kor1/camera_door#90',106]]){
 const site=reports.find(r=>r.key===script);
 assert.equal(site.map,map);
 assert.equal(site.no,no);
 const tries=site.tries;
 assert(tries.length>=2,'Run the stock and configured profiles');
 for(const t of tries){
  assert(t.match&&t.sp.endsWith('disable')&&t.nic.endsWith('disable'),JSON.stringify(t));
  assert.equal(t.a,t.b);
  if(no===106){
   assert.equal(t.ms,2750);
   assert.equal(t.ms2,2750);
   assert.equal(t.drift,0);
   assert.equal(t.voiceDrift,0);
   assert.deepEqual(t.peak.slice(0,4),[0,0,0,0]);
  }
  console.log(t.run,script,t.ms,t.ms2,'peak view differences',t.peak);
 }
}
