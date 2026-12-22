// Compare normal map entries on the server's ENABLE clock, including loading-time lead.
const fs=require('fs'),p=require('path'),{lines,parse,metrics,csv}=require('./camera-compare.cjs');
function entry(map,sp,nic){
 const l=lines(sp,'sp',map),r=lines(nic,'nic',map),a=parse(l),b=parse(r);
 const extra=r.match(/CAMPENTRY start=(\d+) entered=(\d+) previous=(\d+)(?: lead=(\d+))?/);
 const clocks=[a.epoch,a.server,a.samples[0]?.[0]-a.server,b.server-Number(extra?.[1]),b.server-Number(extra?.[2]),b.samples[0]?.[0]-b.server,Number(extra?.[4]||0)].map(v=>Number.isFinite(v)?v:null);
 const {peak,ticks,omitted}=metrics(a,b,true);
 const status=!(l&&r)?'pending':!a.samples.length||!b.samples.length?'no view':ticks.length<20?'sparse':peak[0]>1||Math.max(...peak.slice(1))>.15?'difference':'within';
 return {map,clocks,status,peak,ticks,omitted,sp:a.samples.length,nic:b.samples.length,spFirst:a.samples[0],nicFirst:b.samples[0]};
}
if(require.main===module){
 const [sp,nic,out]=process.argv.slice(2);
 const maps=new Set([sp,nic].flatMap(d=>d.split(',')).flatMap(root=>['sp','nic'].flatMap(s=>{
  const f=p.join(root,s,'steps.jsonl');
  return fs.existsSync(f)?fs.readFileSync(f,'utf8').trim().split('\n').filter(Boolean).map(l=>JSON.parse(l).map):[];
 })));
 const rows=[...maps].map(m=>entry(m,sp,nic));
 for(let r of rows)console.log(r.map,r.clocks.join('/'),r.status,r.peak.join('/'));
 if(out){
  fs.mkdirSync(out,{recursive:true});
  fs.writeFileSync(p.join(out,'openings.json'),JSON.stringify(rows));
  fs.writeFileSync(p.join(out,'openings.csv'),csv([['Map','SP client time','SP server time','SP first frame delay','NicJK map time','NicJK time since join','NicJK first frame delay','Startup lead','Result','SP frames','NicJK frames','Samples','Position max','Pitch max','Yaw max','Roll max','FOV max'],...rows.map(r=>[r.map,...r.clocks,r.status,r.sp,r.nic,r.ticks.length,...r.peak])]));
 }
}
module.exports={entry};
