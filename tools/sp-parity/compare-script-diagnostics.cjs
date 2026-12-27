// Compare omissions by name and map. One engine can log the same failure
// several times, so repeated console lines are evidence, not extra commands.
'use strict';
const fs=require('node:fs'),assert=require('node:assert/strict');
const {recordings}=require('./replay-actors.cjs'),{csv}=require('./speed-report.cjs');
const labels=['Map','Step','Diagnostic','Name','SP lines','NicJK lines','SP camera sites','NicJK camera sites','Seen in'];
const include=s=>/^(?:Can't find scripts\/|Could not open file 'scripts\/|WARNING: .*invalid affect\(\) target|ROFF camera playback failed|(?:ERROR|WARNING): RunScript:)/i.test(s);
function category(s){
 let m=/^(?:Can't find |Could not open file '?)scripts\/([a-z0-9_./\\-]+\.ibi)'?\s*$/i.exec(s);
 if(m)return ['script',m[1].toLowerCase().replaceAll('\\','/')];
 m=/^WARNING:\s*'([^']+)'\s*:\s*invalid affect\(\) target/i.exec(s);
 if(m)return ['affect',m[1].toLowerCase()];
 m=/^ROFF camera playback failed:?\s*(.*)/i.exec(s);
 if(m)return ['camera path',m[1].toLowerCase()];
 m=/^(?:ERROR|WARNING): RunScript:\s*Script was not found and could not be loaded!+\s*([a-z0-9_./\\-]+)$/i.exec(s);
 if(m)return ['script',m[1].toLowerCase().replaceAll('\\','/').replace(/\.ibi$/,'')+'.ibi'];
}
function diagnostics(text){
 const signals=new Map();
 let site=0;
 for(const line of text.split(/\r?\n/)){
  const m=/^DEBUG: .*?: QA_SITE (\d+); /.exec(line);
  if(m)site=+m[1];
  if(line.includes(': camera( DISABLE )'))site=0;
  if(!include(line))continue;
  const item=category(line);
  if(!item)continue;
  const key=item.join('|');
  if(!signals.has(key))signals.set(key,{item,hits:0,sites:new Set()});
  const v=signals.get(key);
  ++v.hits;v.sites.add(site||'outside');
 }
 return signals;
}
function compare(sp,nic){
 assert.deepEqual(sp.map(s=>s.rec.map),nic.map(s=>s.rec.map),'Map order differs');
 const rows=[labels],sites=s=>s?[...s.sites].join(' '):'';
 for(const [i,s] of sp.entries()){
  const n=nic[i];
  for(const key of ['speed','requestedSkill','skipMode','protectedRun','darkChoice','chain'])
   assert.equal(s.rec[key]||false,n.rec[key]||false,'Different '+key+' for '+s.rec.map);
  const a=diagnostics(s.data),b=diagnostics(n.data);
  for(const k of [...new Set([...a.keys(),...b.keys()])].sort()){
   const x=a.get(k),y=b.get(k);
   rows.push([s.rec.map,s.rec.idx,...(x||y).item,x?.hits||0,y?.hits||0,sites(x),sites(y),x&&y?'both':x?'SP':'NicJK']);
  }
 }
 return rows;
}
module.exports={include,diagnostics,compare};
if(require.main===module){
 const [out,paired]=process.argv.slice(2);
 if(!out||!paired)throw Error('Use output.csv followed by the paired route directory');
 const rows=compare(...['sp','nic'].map(side=>recordings(paired,side,include)));
 fs.writeFileSync(out,csv(rows));
 const counts={};
 for(const r of rows.slice(1)){const k=r[2]+' '+r.at(-1);counts[k]=(counts[k]||0)+1;}
 console.log(counts);
}
