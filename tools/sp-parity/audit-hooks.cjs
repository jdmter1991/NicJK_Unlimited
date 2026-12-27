// Check entity hooks against mounted campaign script inventories.
const fs=require('node:fs'),path=require('node:path');
const [ja,jo,output]=process.argv.slice(2);
const read=(dir,file)=>JSON.parse(fs.readFileSync(path.join(dir,file)));
const norm=s=>s.toLowerCase().replace(/\\/g,'/').replace(/^scripts\//,'').replace(/\.ibi$/,'');
const scripts=new Set([ja,jo].flatMap(d=>Object.keys(read(d,'scene-raw.json')).filter(x=>/\.ibi$/i.test(x)).map(norm)));
const rows=[['Campaign','Map','Entity','Class','Targetname','Field','Unresolved hook','Direct target references']];
for(const [dir,game] of [[ja,'JA'],[jo,'JO']]){
 const raw=read(dir,'route-raw.json');
 for(const {map} of read(dir,'route-plan.json').maps){
  const entities=[...raw[map].text.matchAll(/\{([^{}]*)\}/g)].map(([,s])=>Object.fromEntries([...s.matchAll(/"([^"]+)"\s*"([^"]*)"/g)].map(([,k,v])=>[k.toLowerCase(),v.toLowerCase()])));
  for(const [id,e] of entities.entries())for(const [field,v] of Object.entries(e)){
   if(!/script$/.test(field)||!v||!/^[-a-z0-9_./\\]+$/.test(v)||scripts.has(norm(v)))continue;
   if(e.classname?.startsWith('npc_')&&/^bs_(default|advance_fight|sleep|follow_leader|jump|search|wander|noclip|remove|cinematic)$/.test(v))continue;
   const targets=entities.flatMap((f,i)=>e.targetname&&Object.entries(f).some(([k,w])=>/^(?:target\d*|npc_target\d*|opentarget|closetarget|paintarget|deathtarget|usetarget)$/.test(k)&&w===e.targetname)?[i]:[]);
   rows.push([game,map,id,e.classname,e.targetname||'',field,v,targets.join(' ')]);
  }
 }
}
fs.writeFileSync(output,rows.map(row=>row.map(x=>'"'+String(x).replaceAll('"','""')+'"').join(',')).join('\r\n')+'\r\n');
for(const c of ['JA','JO']){let a=rows.filter(r=>r[0]===c);console.log(c,a.length,'hooks',new Set(a.map(r=>r[6])).size,'distinct references',new Set(a.map(r=>r[1])).size,'maps')}
