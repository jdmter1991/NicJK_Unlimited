// Plan a new, bounded pass over unreached destinations. IDs select rows
// from the current local plan. Never accept coordinates or commands here.
const fs=require('node:fs'),path=require('node:path');
const {select}=require('./trigger-filter.cjs');
function retry(inputs,missing,maps='all'){
 const planned=[];
 if(!missing||typeof missing!=='object'||Array.isArray(missing))throw Error('Use unreached.json');
 for(const m of Object.keys(missing))if(!Object.hasOwn(inputs,m))throw Error('Map absent from local plan '+m);
 let result=inputs;
 for(const m of maps==='all'?Object.keys(inputs):maps.split(',')){
  if(!Object.hasOwn(inputs,m)||!/^[a-z0-9_]+$/.test(m)||planned.includes(m))throw Error('Unexpected map '+m);
  if(!Object.hasOwn(missing,m))continue;
  const ids=missing[m];
  if(!Array.isArray(ids)||ids.some(v=>!Number.isSafeInteger(v)||v<0))throw Error('Expected BSP IDs for '+m);
  if(!ids.length)continue;
  const keep=inputs[m].filter(q=>ids.includes(q[0])).map(q=>q[0]);
  if(keep.length!==ids.length)throw Error('Missing or repeated local destination for '+m);
  planned.push(m);result=select(result,m,keep.join(','));
 }
 return {inputs:result,maps:planned.join(',')};
}
if(require.main===module){
 const [dir,file,maps]=process.argv.slice(2),src=path.join(dir,'inputs.json'),read=f=>JSON.parse(fs.readFileSync(f,'utf8'));
 const r=retry(read(src),read(file),maps);
 if(r.maps){fs.writeFileSync(src,JSON.stringify(r.inputs));console.log(r.maps)}
}
module.exports={retry};
