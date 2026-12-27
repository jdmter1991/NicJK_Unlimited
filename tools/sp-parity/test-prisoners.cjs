// Check executed escape cameras and the actors sampled at the trigger.
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const {extract,paired}=require('./trigger-report.cjs');
const map='t2_rancor',dirs=process.argv.slice(2);
if(!dirs.length)throw Error('Supply paired T2_Rancor run folders.');
for(const dir of dirs){
 const read=f=>fs.readFileSync(path.join(dir,f),'utf8');
 const plan=JSON.parse(read('trigger-plan.json')),goals=JSON.parse(read('inputs.json'))[map];
 const ids=goals.map(q=>q[0]);
 assert.deepEqual(ids,ids.length===3?[197,198,680]:[198,199,789,197,680]);
 const clips=[];
 for(const side of ['sp','nic']){
  const rows=read(side+'/attempts.jsonl').trim().split('\n').map(JSON.parse).filter(a=>a.map===map);
  assert.equal(rows.length,1,side+' needs one attempt');
  const a=rows[0], log=read(side+'/step-'+a.idx+'.log');
  const r=extract(plan,goals,a,log);
  assert.deepEqual(r.issues,[],side+' validation');
  assert.equal(a.goals,ids.length,side+' incomplete route');
  assert.equal(a.starts,a.stops,side+' unclosed camera');
  assert.equal(r.found.length,ids.length+1,side+' expected automatic opening and one start per destination');
  const escape=r.found.filter(c=>c.no===48);
  assert.equal(escape.length,1);
  assert.equal(escape[0].trigger,680);
  assert.equal(escape[0].end,'disable');
  const prisoners=log.split(/\r?\n/).filter(l=>/^SPEED_ACTOR t2_rancor \d+ camera 680 .* jail1_cell[1-4]_prisoner1$/.test(l)).map(l=>l.split(' '));
  assert.deepEqual(prisoners.map(v=>v.at(-1)).sort(),[1,2,3,4].map(i=>'jail1_cell'+i+'_prisoner1'),side+' missing or duplicated actor');
  for(const p of prisoners){
   assert.equal(+p[6],100,side+' health '+p.at(-1));
   assert.equal(+p[7],0,side+' armed '+p.at(-1));
  }
  clips.push(r.found);
  console.log(path.basename(dir),side,'4 healthy, unarmed prisoners, escape',escape[0].ms+' ms. Route stop',a.status,a.failure||'');
 }
 const [sp,nic]=clips;
 assert.deepEqual(sp.map(q=>q.no),nic.map(q=>q.no));
 for(const [i,s] of sp.entries())assert(paired(s,nic[i]).match,'Camera sequence differs at '+s.no);
 console.log('Matched camera sequences through ending',sp.map(q=>q.no).join(', '));
}
