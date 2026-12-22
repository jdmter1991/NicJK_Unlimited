// Compare ICARUS debug traces from two plays of the same branch.
// Match the same assignment ordinal on the same actor within a camera sequence.
const fs=require('node:fs');
const [ref,test,csv,limit='500']=process.argv.slice(2);
if(!test)throw Error('node compare-scene.cjs SP-LOG TEST-LOG [output.csv] [max-delta-ms]');
function collect(file){
 const list=new Map(),seq=new Map(),data=fs.readFileSync(file,'latin1').replace(/\^[0-9]/g,'');
 let start=null,scene=0;
 for(const [,actor,cmd,time] of data.matchAll(/DEBUG: ([^\r\n(]+)\(\d+\): (camera\(.*?|set\( "SET_(?:ANIM_BOTH|ANIM_UPPER|ANIM_LOWER|ANIM_HOLDTIME_\w+|LOOK_TARGET|NAVGOAL|WALKING|WEAPON|SABER\w*|FACE\w+)".*?|sound\(.*?)\s*;\s*\[(\d+)\]/g)){
  if(cmd==='camera( ENABLE )'){scene++;start=+time}
  if(start===null)continue;
  const owner=cmd.startsWith('camera(')?'camera':actor;
  const type=cmd.match(/^set\( "(SET_\w+)"/)?.[1]||cmd.match(/^camera\( (\w+)/)?.[1]||'sound';
  const base=[scene,owner,type].join('/');
  const i=(seq.get(base)||0)+1;seq.set(base,i);
  list.set(base+'/'+i,{value:cmd.replace(/\.000000\b/g,'').replace(/\s+/g,' '),ms:+time-start,owner,type});
  if(cmd==='camera( DISABLE )')start=null;
 }
 if(!scene||start!==null)throw Error(file+' needs a complete camera trace');
 return list;
}
const a=collect(ref),b=collect(test),rows=[['Cue','SP command','Test command','SP ms','Test ms','Test minus SP ms']];
let mismatch=0,worst=0,total=0;
const counts={};
for(const key of new Set([...a.keys(),...b.keys()])){
 const x=a.get(key),y=b.get(key),delta=(y&&x)?y.ms-x.ms:null;
 rows.push([key,x?.value,y?.value,x?.ms,y?.ms,delta]);
 if(!x||!y||x.value!==y.value){if(mismatch<3)console.warn('Different',key,x?.value,y?.value);mismatch++;continue}
 worst=Math.max(worst,Math.abs(delta));total+=Math.abs(delta);
 const kind=x.owner==='camera'?'camera':x.type;counts[kind]=(counts[kind]||0)+1;
}
if(csv)fs.writeFileSync(csv,rows.map(r=>r.map(v=>'"'+String(v??'').replaceAll('"','""')+'"').join(',')).join('\r\n')+'\r\n');
console.log('SP',a.size,'test',b.size,'mismatches',mismatch,'peak offset',worst,'ms, mean absolute offset',(total/(rows.length-1-mismatch)).toFixed(1),'ms',JSON.stringify(counts));
if(mismatch||worst>Number(limit))process.exitCode=1;
