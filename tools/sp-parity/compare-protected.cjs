// Compare two independently captured, protected encounter probes. Keep all
// protected measurements in their own report, outside campaign coverage.
const fs=require('node:fs'),path=require('node:path'),zlib=require('node:zlib'),assert=require('node:assert/strict');
const {extract,paired}=require('./trigger-report.cjs');
const {csv}=require('./speed-report.cjs');
const [ref,test,out]=process.argv.slice(2);
assert(out,'Supply SP run, NicJK run and a fresh CSV path');
const read=f=>fs.readFileSync(f,'utf8').trim();
function collect(root,side){
 const base=path.join(root,side),file=f=>path.join(base,f);
 const plan=JSON.parse(read(path.join(root,'trigger-plan.json'))),inputs=JSON.parse(read(path.join(root,'inputs.json')));
 const a=JSON.parse(read(file('attempts.jsonl')));
 assert(a.side===side&&a.idx===0&&['taspir2','vjun3'].includes(a.map));
 const gz=fs.readdirSync(base).filter(f=>f.endsWith('.gz'));assert.equal(gz.length,1);
 const log=zlib.gunzipSync(fs.readFileSync(file(gz[0]))).toString('latin1').replace(/\^[0-9]/g,'');
 const duel=log.indexOf('SPEED_DUEL '+a.map+' ');
 assert(duel>=0,'No encounter');
 const on=log.search(/godmode ON/i);
 assert(on>=0&&on<duel&&!/godmode OFF/i.test(log),'No verified protection for '+side);
 const r=extract(plan,inputs[a.map],a,read(file('step-0.log')));
 assert.deepEqual(r.issues,[]);
 assert(Number.isInteger(a.skill)&&a.skill===a.requestedSkill);
 for(const c of r.found)c.skill=a.skill;
 const sites=r.found.map(c=>c.no);
 const route=read(file('inputs-0.txt'));
 if(a.map==='taspir2'){
  const dark=/^1218 9 /m.test(route),pick=dark?98:99,end=dark?97:96;
  assert(log.includes('SP_INGAME_LSDS_CHOICE'));
  assert(log.includes(dark?'QA_CHOICE_ATTACK':'QA_CHOICE_MERCY'));
  assert(log.includes('QA_SITE '+pick+';')&&log.indexOf('QA_SITE '+pick+';')<duel);
  assert(!sites.includes(dark?99:98)&&!sites.includes(dark?96:97));
  const ending=log.indexOf('QA_SITE '+end+';');
  assert(ending>duel&&log.search(/SPEED_EXIT (?:maps\/)?taspir2(?:\.bsp)? /i)>ending,'Incomplete ending');
  assert.deepEqual(sites.slice(-2),[pick,end]);
  assert.equal(a.status,'exit-trigger');assert.match(a.exit,/^(?:maps\/)?kor1(?:\.bsp)?$/i);
 }else{
  const intro=log.indexOf('QA_SITE 3;'),boss=log.search(/SPEED_DUEL vjun3 \d+ 87 /),outro=log.indexOf('QA_SITE 4;');
  if(intro>=0)assert(log.search(/SPEED_DUEL vjun3 \d+ 582 /)===duel&&duel<intro,'Missing Reborn encounter');
  if(outro>=0)assert(intro>=0&&boss>intro&&outro>boss,'Boss fight out of order');
  if(a.status==='exit-trigger'){
   assert.deepEqual(sites,[3,4]);assert.match(a.exit,/^(?:maps\/)?academy5(?:\.bsp)?$/i);
   assert(log.search(/SPEED_EXIT (?:maps\/)?vjun3(?:\.bsp)? /i)>outro);
  }
 }
 const warnings=(a.unfinished||[]).map(u=>u.goal+' at '+u.hp+' HP');
 // Old probes logged live health but did not explicitly record timeout.
 // Distinguish the door encounter from the scripted boss surrender.
 if(a.map==='vjun3'&&!warnings.length){
  const land=log.match(/SPEED_LAND vjun3 (\d+) \d+ 582 /);
  const leave=log.match(/SPEED_LEAVE vjun3 (\d+) \d+ 582 /);
  if(land&&leave&&leave[1]-land[1]>=90000){
   const last=[...log.slice(land.index,leave.index).matchAll(/QA_COUNTER (\d+) 582 \d+ (\d+) (\d+) /g)].at(-1);
   if(last&&+last[2]&&+last[3])warnings.push('582 last observed at '+last[3]+' HP');
  }
 }
 console.log(side,a.map,a.status,a.exit,sites.join(','),warnings);
 return {meta:[a.map,a.speed,a.skill,route,plan.sites],found:r.found,warnings:warnings.join(', ')};
}
const sp=collect(ref,'sp'),nic=collect(test,'nic');
assert.deepEqual(sp.meta,nic.meta,'Different inputs or inventory');
const header=['Map','Mode','Site','Occurrence','SP ending','NicJK ending','Camera match','State','Reason','SP ms','NicJK ms','Camera drift ms','Voice drift ms','Views','Within','Position','Pitch','Yaw','Roll','FOV'];
const rows=[header];
for(const id of new Set([...sp.found,...nic.found].map(c=>c.no))){
 const [a,b]=[sp,nic].map(x=>x.found.filter(c=>c.no===id));
 for(let i=0;i<Math.max(a.length,b.length);i++){
  const p=paired(a[i],b[i]);
  rows.push([sp.meta[0],'Protected',id,i+1,a[i]?.end,b[i]?.end,p.match,p.state,p.why,a[i]?.ms,b[i]?.ms,p.drift,p.voiceDrift,p.lens?.ticks.length,p.inRange,...(p.lens?.peak||Array(5).fill(''))].map(v=>v??''));
 }
}
assert(rows.length>1);
rows[0].push('SP unfinished','NicJK unfinished');
for(const row of rows.slice(1))row.push(sp.warnings,nic.warnings);
fs.writeFileSync(out,csv(rows),{flag:'wx'});
