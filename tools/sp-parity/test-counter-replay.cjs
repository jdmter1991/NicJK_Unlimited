// Run after trigger-report.cjs with the stock pair and paired MD fixture.
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const [audit,...dirs]=process.argv.slice(2);
assert.equal(dirs.length,3,'Provide audit.json, SP folder, stock NicJK folder, MD NicJK folder');
const {reports}=JSON.parse(fs.readFileSync(audit,'utf8'));
const traces=dirs.map((dir,i)=>{
 const read=f=>fs.readFileSync(path.join(dir,f),'utf8').trim();
 const a=JSON.parse(read('attempts.jsonl'));
 assert.equal(a.map,'t1_sour');
 assert.equal(a.side,i?'nic':'sp');
 assert.equal(a.skill,1);
 assert(a.profile);
 assert.equal(a.exit,'+ingameMissionSelect');
 assert.equal(a.starts,4);
 assert.equal(a.stops,4);
 const s=read('step-0.log').split(/\r?\n/);
 assert.deepEqual(s.filter(x=>x.includes('QA_SITE ')).map(x=>+x.match(/QA_SITE (\d+)/)[1]),[23,24,25,26]);
 const start=s.findIndex(x=>x.includes('QA_SITE 26;'));
 const at=x=>Number(x.match(/\[(\d+)\]/)[1]);
 return s.slice(start).filter(x=>/sound\(.*chan_voice/i.test(x)).map(x=>[x.split('/').pop().split('.')[0],at(x)-at(s[start])]);
});
for(const id of [23,24,25,26]){
 const t=reports.find(x=>x.no===id).tries;
 assert.equal(t.length,2);
 for(const r of t){
  assert(r.match);
  if(id===25) {
   assert.equal(r.inRange,r.samples);assert(r.samples>0);
   assert.equal(r.ms,r.ms2);assert.equal(r.drift,0);assert.equal(r.voiceDrift,0);
  }
  console.log(id,r.run,r.ms,r.ms2,r.why);
 }
}
assert(traces[0].length>0);
for(const t of traces.slice(1))assert.deepEqual(t.map(x=>x[0]),traces[0].map(x=>x[0]));
console.log('Line,SP ms,Stock minus SP ms,MD minus SP ms');
traces[0].forEach(([name,time],i)=>console.log([name,time,...traces.slice(1).map(t=>t[i][1]-time)].join(',')));
