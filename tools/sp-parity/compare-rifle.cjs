// Compare the first scripted shot and first shot at the player without
// relying on engine-specific actor IDs. Keep incomplete attempts visible.
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const [output,...specs]=process.argv.slice(2);
const rows=[['Run','Engine','Skill','Profile','Shot type','Shot ms','Speed','Damage','Splash','Radius','Current aim','Outcome','Final HP']];
for(const spec of specs){
 const [tag,dir]=spec.split('|');assert(dir&&/^[a-z0-9-]+$/.test(tag));
 for(const side of ['sp','nic']){
  const read=n=>fs.readFileSync(path.join(dir,side,n),'utf8').trim();
  const a=read('attempts.jsonl').split(/\r?\n/).map(JSON.parse).find(x=>x.map==='t2_dpred');
  assert(a&&a.profile&&a.side===side&&!a.protectedRun&&!a.skipMode&&a.requestedSkill===a.skill);
  const items=read('step-'+a.idx+'.log').split(/\r?\n/);
  const start=items.findIndex(l=>l.includes('QA_SITE 39;'));
  const close=items.findIndex((l,i)=>i>start&&l.includes('camera( DISABLE )'));
  const move=items.findIndex((l,i)=>i>close&&l.includes('SPEED_LAND '));
  assert(start>=0&&close>start);
  let count=0;
  for(let i=start;i<(move>close?move:items.length);i++){
   const m=items[i].match(/^SPEED_RIFLE (\d+) (\d+) rax (-?\d+) (\d+) (\d+) (\d+) (\d+) (-?\d+)$/);
   if(!m)continue;
   const [,time,,target,...data]=m;
   const type=i<close?'script':+target===0?'player':'other';
   if(type==='script')count++;
   rows.push([tag,side,a.skill,a.profile,type,time,...data,a.status,a.hp]);
  }
  assert(count,side+' has no scripted shot');
 }
}
fs.writeFileSync(output,rows.map(row=>row.map(q=>'"'+String(q).replaceAll('"','""')+'"').join(',')).join('\n')+'\n',{flag:'wx'});
console.log(rows.length-1,'rifle shots');
