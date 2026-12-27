// Diagnostic only. Compare the view just before procedural camera shake with
// the rendered view on identical time samples. Do not edit the route verdict.
'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const {recordings}=require('./replay-actors.cjs'),{closed,extract,viewDifferences}=require('./trigger-report.cjs');
const {csv}=require('./speed-report.cjs');
const json=f=>JSON.parse(fs.readFileSync(f,'utf8'));
const labels=['Map','Site','Paired views','Rendered outside','Before shake outside','Only rendered outside','Only before shake outside','First before shake outside ms','Position','Pitch','Yaw','Roll','FOV'];
function read(dir,side){
 const plan=json(path.join(dir,'trigger-plan.json')),inputs=json(path.join(dir,'inputs.json')),out=new Map();
 for(const {rec,data} of recordings(dir,side)){
  const get=log=>extract(plan,inputs[rec.map],rec,log);
  const step=get(fs.readFileSync(path.join(dir,side,'step-'+rec.idx+'.log'),'utf8'));
  assert.equal(step.issues.length,0,rec.map+' '+step.issues);
  const raw=get(data),base=get(data.replace(/^CAMPLENS .*$/gm,'').replace(/^CAMPBASE /gm,'CAMPLENS '));
  for(const sample of [raw,base]){
   assert.equal(sample.invalid.length,0);
   assert.deepEqual(sample.found.map(x=>x.no),step.found.map(x=>x.no));
  }
  for(const [i,s] of step.found.entries()){
   if(!closed(s)||!s.ms)continue;
   const a=raw.found[i].view,b=base.found[i].view;
   assert.deepEqual(a.cmd,s.view.cmd,rec.map+' different camera commands in raw log');
   assert.equal(a.server,s.view.server);
   assert.equal(b.server,a.server);
   assert(!out.has(s.no),'Repeated start needs an explicit pair');
   out.set(s.no,{map:rec.map,ms:s.ms,a,b});
  }
 }
 return out;
}
const outside=t=>t[15]>1||t.slice(16).some(v=>v>.15);
function compare(dir){
 const sp=read(dir,'sp'),nic=read(dir,'nic'),rows=[labels];
 for(const [no,u] of sp){
  const v=nic.get(no);
  if(!v)continue;
  assert.equal(u.map,v.map);
  const span=Math.min(u.ms,v.ms);
  const ticks=key=>viewDifferences(u[key],v[key],span).ticks;
  const rendered=new Map(ticks('a').map(t=>[t[0],outside(t)])),matched=ticks('b').filter(t=>rendered.has(t[0]));
  const bad=matched.filter(outside),shown=t=>rendered.get(t[0]);
  const peak=[15,16,17,18,19].map(i=>matched.length?Math.max(...matched.map(t=>t[i])):null);
  rows.push([u.map,no,matched.length,matched.filter(shown).length,bad.length,matched.filter(t=>shown(t)&&!outside(t)).length,bad.filter(t=>!shown(t)).length,bad[0]?.[0],...peak]);
 }
 if(!rows.slice(1).some(r=>r[2]))throw Error('Missing paired base camera samples');
 return rows;
}
if(require.main===module){
 const rows=compare(process.argv[2]);
 fs.writeFileSync(process.argv[3],csv(rows));
 for(const row of rows.slice(1))console.log(row.join(' '));
}
module.exports={compare,read};
