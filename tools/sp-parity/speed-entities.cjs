const fs=require('fs');
function entities(raw,key){
 const {text,models}=raw[key],md=Buffer.from(models,'base64');
 return [...text.matchAll(/\{([^{}]*)\}/g)].map(([,s],id)=>{
  let e=Object.fromEntries([...s.matchAll(/"([^"]+)"\s*"([^"]*)"/g)].map(([,k,v])=>[k.toLowerCase(),v.toLowerCase()]));e.id=id;
  if(e.origin)e.pos=e.origin.split(/\s+/).map(Number);
  if(/^\*\d+$/.test(e.model)){
   const off=Number(e.model.slice(1))*40;
   e.min=[0,4,8].map(i=>md.readFloatLE(off+i));e.max=[12,16,20].map(i=>md.readFloatLE(off+i));
   // Inline brush bounds are model-relative. Translate to the authored
   // spawn origin before deriving the center used by the route planner.
   if(e.origin){
    const origin=e.origin.trim().split(/\s+/).map(Number);
    if(origin.length!==3||!origin.every(Number.isFinite))throw Error(key+' invalid brush origin '+id);
    for(let i=0;i<3;i++){e.min[i]+=origin[i];e.max[i]+=origin[i];}
   }
   e.pos=e.min.map((x,i)=>Math.round((x+e.max[i])/2));
  }
  return e;
 });
}
module.exports={entities};
if(require.main===module){
 let [data,maps,filter='^info_player|^trigger_|^target_(?:autosave|level_change)']=process.argv.slice(2),r=JSON.parse(fs.readFileSync(data)),p=new RegExp(filter,'i');
 for(const m of maps.split(',')){
  console.log(m);
  for(const e of entities(r,m))if(p.test(e.classname+' '+[e.targetname,e.target,e.usescript].join(' ')))console.log(e.id,e.classname.replace('trigger_','tr_').replace('target_','t_'),e.pos?.join(','),[e.targetname,e.target,e.usescript,e.message,e.spawnflags].filter(Boolean).join(' '));
 }
}
