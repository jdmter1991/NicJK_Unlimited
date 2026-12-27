// Read-only planner. No map or game assets are written to the game installation.
const fs=require('node:fs'),path=require('node:path'),{parse}=require('./scene-parse.cjs');
const dir=process.argv[2]||__dirname,read=n=>JSON.parse(fs.readFileSync(path.join(dir,n)));
const raw=read('route-raw.json'),scripts=read('scene-raw.json'),ibi={};
const maps='academy5 academy2 vjun3 yavin1 yavin1b yavin2 academy1 t1_danger t1_fatal t1_inter t1_rail t1_sour t1_surprise hoth2 hoth3 academy3 t2_dpred t2_rancor t2_rogue t2_trip t2_wedge vjun1 vjun2 academy4 t3_bounty t3_byss t3_hevil t3_rift t3_stamp taspir1 taspir2 academy6 kor1 kor2'.split(' ');
for(let [name,v] of Object.entries(scripts))if(name.endsWith('.ibi'))ibi[name.slice(8,-4)]=parse(v);
const norm=v=>String(v||'').trim().toLowerCase().replace(/\\/g,'/').replace(/^scripts\//,'').replace(/\.ibi$/,'');
const safe=/^[a-z0-9_][a-z0-9_.-]*$/i;
const camera=a=>a[0]===35&&a[1]===62;
const results=[],support=[];
for(const map of maps){
 const {text,models}=raw[map],md=Buffer.from(models,'base64');
 const entities=[...text.matchAll(/\{([^{}]*)\}/g)].map(([all,body],id)=>{
  let e=Object.fromEntries([...body.matchAll(/"([^"]+)"\s*"([^"]*)"/g)].map(([,k,v])=>[k.toLowerCase(),norm(v)]));e.id=id;
  if(/^\*\d+$/.test(e.model)){
   const off=Number(e.model.slice(1))*40;
   if(off+24<=md.length)e.center=[0,4,8].map(i=>Math.round((md.readFloatLE(off+i)+md.readFloatLE(off+i+12))/2));
  }
  return e;
 });
 // ICARUS tag("name", ORIGIN) is logged by both clients as a vector.
 // Resolve only unambiguous stationary BSP tags, never actor positions.
 const tags=new Map();
 for(const e of entities){
  if(e.classname!=='ref_tag'||!e.targetname)continue;
  const xyz=e.origin?.split(/\s+/).map(Number);
  tags.set(e.targetname,!tags.has(e.targetname)&&xyz?.length===3&&xyz.every(Number.isFinite)?xyz:null);
 }
 const local=Object.keys(ibi).filter(s=>s.split('/')[0]===(map==='t2_dpred'?'t2_dpredicament':map==='yavin1b'?'yavin1':map));
 // Include shared camera scripts reached through map entities and RUN.
 const linked=new Set(local);
 for(const e of entities)for(const [field,file] of Object.entries(e)){
  if(field.includes('script')&&ibi[file])linked.add(file);
 }
 for(const file of linked)for(const a of ibi[file]){
  if(a[0]===32&&ibi[norm(a[1])])linked.add(norm(a[1]));
 }
 for(const file of linked)if(!local.includes(file)&&file.startsWith('common/'))local.push(file);
 const scenes=[];
 for(const script of local.sort()){
  const ops=ibi[script], count=ops.filter(camera).length;
  if(map.startsWith('yavin1')){
   // The sequel uses the original script directory. Inspect actual bindings.
   const onSecond=raw.yavin1b.text.toLowerCase().includes('"'+script+'"');
   if(onSecond!==(map==='yavin1b'))continue;
  }
  if(!count){if(ops.some(a=>a[0]===35))support.push({map,script});continue}
  let names=new Set([script]),parents=new Set(),changed=true;
  while(changed){
   changed=false;
   for(const k of local)if(!names.has(k)&&ibi[k].some(a=>a[0]===32&&names.has(norm(a[1])))){names.add(k);parents.add(k);changed=true}
  }
  let bindings=[];
  for(const e of entities)for(const [field,file] of Object.entries(e)){
   if(!field.includes('script')||!names.has(file))continue;
   let name=e.targetname||'',owner=e.npc_targetname||name;
   let sources=entities.filter(x=>name&&[x.target,x.target2,x.target3,x.opentarget,x.paintarget,x.deathtarget,x.closetarget].includes(name));
   const via=sources.filter(x=>x.classname?.startsWith('trigger_')&&x.center).map(x=>({id:x.id,center:x.center}));
   bindings.push({id:e.id,kind:e.classname,field,file,name,owner,via,sources:sources.map(x=>x.classname)});
  }
  const action=bindings.find(b=>b.field==='usescript'&&b.kind==='target_scriptrunner'&&safe.test(b.name))||bindings.find(b=>b.field==='usescript'&&safe.test(b.name));
  const touch=bindings.flatMap(b=>b.via)[0]||bindings.map(b=>entities[b.id]).find(e=>e.classname?.startsWith('trigger_')&&e.center);
  const automatic=!!bindings.find(b=>b.sources.includes('info_player_start')||b.name==='start_level'||['worldspawn','info_player_start'].includes(b.kind))||/\/(intro|intro[12]|introcinematic|level_start|playerspawn|intermission|intro_jarrod2)$/.test(script);
  const alternate=/skip|\/(tempkyle|water_remove_dan)$/.test(script);
  const binds=bindings[0];
  const cmd=touch?'setviewpos '+touch.center.join(' ')+' 0':action?'use '+action.name:binds&&safe.test(binds.owner)?'runscript '+binds.owner+' '+binds.file:'runscript '+script;
  const mode=alternate?'alternate':automatic?'entry':touch?'touch':action?'target':binds&&safe.test(binds.owner)?'owner':'isolated';
  const skip=ops.find(a=>a[0]===26&&a[1]==='SET_CINEMATIC_SKIPSCRIPT')?.[2];
  const moves=ops.filter(a=>a[0]===35&&a.length>=6).map(a=>a.slice(1,6));
  const sig=ops.filter(a=>[20,26].includes(a[0])&&typeof a[2]==='string'&&(/SKIP|ANIM/.test(a[1])||a[0]===20)).map(a=>norm(a[2]));
  const sites=ops.flatMap((a,i)=>camera(a)?[i]:[]);
  const dependencies=[...new Set(ops.filter(a=>a[0]===19&&typeof a[1]==='string'&&norm(a[1])!=='player').map(a=>norm(a[1])))];
  const startsActors=ops.filter(a=>a[0]===30).map(a=>norm(a[1]));
  const requires=dependencies.filter(actor=>!entities.some(e=>e.npc_targetname===actor&&startsActors.includes(e.targetname)));
  const randomWaits=ops.filter(a=>a[0]===23&&a[1]===1266679808).length;
  const tagMoves=moves.filter(v=>v[0]===59&&v[1]===1111752704&&v[3]===54)
    .map(v=>tags.get(norm(v[2]))).filter(Boolean);
  scenes.push({script,count,sites,mode,cmd,skip,bindings,parents:[...parents],moves,tagMoves,sig,requires,randomWaits});
 }
 const playerDoubles=entities.filter(e=>e.classname==='npc_player').map(e=>e.npc_targetname).filter(Boolean);
 results.push({map,playerDoubles,scenes:scenes.sort((a,b)=>(a.mode==='entry'?-1:0)-(b.mode==='entry'?-1:0)||(a.bindings[0]?.id||1e6)-(b.bindings[0]?.id||1e6))});
}
const plan={maps:results,support,shared:Object.keys(ibi).filter(k=>k.startsWith('common/')&&ibi[k].some(camera))};
// Inventory PATH statements even in cutscene helpers and alternate branches.
plan.cameraPaths=[];
for(const [script,ops] of Object.entries(ibi))for(const [instruction,op] of ops.entries()){
 if(op[0]!==35||op[1]!==61||typeof op[2]!=='string')continue;
 const name=norm(op[2]).replace(/\.rof$/,'');
 if(!/^[a-z0-9_./-]+$/.test(name)||name.includes('..')||name.startsWith('/'))throw Error('Invalid camera path in '+script);
 plan.cameraPaths.push({script,instruction,path:'scripts/'+name+'.rof'});
}
fs.writeFileSync(path.join(dir,'route-plan.json'),JSON.stringify(plan,null,1));
const flat=results.flatMap(r=>r.scenes);
console.log(results.length,'maps',flat.length,'scripts',flat.reduce((n,s)=>n+s.count,0),'enable sites',support.length,'camera helpers');
for(const m of results)console.log(m.map,m.scenes.map(s=>s.script.split('/').pop()+':'+s.mode).join(' '));
