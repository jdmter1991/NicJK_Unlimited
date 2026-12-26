// Read authored script links and brush bounds from the local game archives.
// A graph edge is a possible cause. Only a runtime QA_SITE proves execution.
const fs=require('fs'),p=require('path'),{parse}=require('./scene-parse.cjs'),{entities}=require('./speed-entities.cjs');
const norm=v=>String(v||'').trim().toLowerCase().replace(/\\/g,'/').replace(/^scripts\//,'').replace(/\.ibi$/,'');
const cost=(a,b)=>Math.hypot(...a.map((x,i)=>x-b[i]));
const order={
 yavin1b:[329,21,43,318],yavin2:[136,73,649,126,121,160],hoth3:[572,1324,1267,1337],vjun3:[582,918,87],
 t1_sour:[1075,555,556,544],t2_rancor:[198,199,789,197,680],taspir2:[1214,1215,465,621,365,756,335,1218],vjun2:[180,666],
 t3_stamp:[242,241,240],t2_trip:[629,626,275],t2_wedge:[417,1300,1302,1296,1299,1303]
};
// Physical prerequisites are separate from the graph of camera triggers.
// Validate the local BSP before using its entity IDs.
const support={
 yavin1b:[[329,'tree1_runner','Cut the tree before the howler encounter','breakable'],[21,'run_howlers_talk','Fight both howlers to unlock the puzzle','encounter']],
 yavin2:[[73,'remoteroom','Wait in the location checked by Kyle','location'],[649,'roshdroid1','Spawn Rosh and the saber droid']],
 hoth3:[[572,'t506','Spawn comm center actors'],[1267,'t377','Spawn Alora and the player double']],
 t2_trip:[[629,'midcine_spawn','Spawn the mid-mission actors before approaching on the speeder']],
 vjun3:[[582,'t41','Spawn and engage the Reborn who unlocks the last door','encounter']],
 taspir2:[[1214,'t439','Spawn Alora for the first taunt'],[465,'spawn_talk2_guys','Spawn talk 2 actors'],[365,'t446','Spawn talk 3 actors']]
};
function plan(dir,index){
 const read=n=>JSON.parse(fs.readFileSync(p.join(dir,n))),write=(n,v)=>fs.writeFileSync(p.join(dir,n),JSON.stringify(v,null,1));
 const raw=read('route-raw.json'),scripts=read('scene-raw.json'),maps=read('route-plan.json').maps,
 ops={},sites=[],seen=new Set(),offset={},sign=[],goals={},out={};
 for(let name of Object.keys(scripts).sort()){
  const v=scripts[name];
  if(!name.endsWith('.ibi'))continue;
  const k=norm(name),bl=[],bytes=Buffer.from(v,'base64');ops[k]=parse(v,bl);
  let hash=2166136261,start=8;
  for(let b of bytes)hash=Math.imul(hash^b,16777619)>>>0;
  bl.forEach((block,pc)=>{
   const a=ops[k][pc];if(a[0]===35&&a[1]===62)offset[k+'#'+pc]=[hash,bytes.length,start];
   start+=block.length;
  });
 }
 for(let {map,scenes} of maps){
  const es=entities(raw,map),edges=new Map(),add=(k,v)=>{if(!edges.has(k))edges.set(k,new Set);edges.get(k).add(v)};
  for(let e of es){
   for(let [key,v] of Object.entries(e)){
    if(key.includes('script')&&ops[norm(v)])add('s'+norm(v),'e'+e.id);
    if(/^(?:target\d*|npc_target\d*|opentarget|closetarget|paintarget|deathtarget|usetarget|target_(?:open|close))$/.test(key)&&v)add('n'+norm(v),'e'+e.id);
   }
   if(e.targetname)add('e'+e.id,'n'+norm(e.targetname));
   if(e.parm3&&norm(e.usescript).startsWith('common/switch'))add('n'+norm(e.parm3),'e'+e.id);
   if(e.script_targetname&&e.usescript)add('a'+norm(e.script_targetname),'e'+e.id);
  }
  let dirs=new Set(scenes.map(x=>x.script.split('/')[0]));dirs.add(map);dirs.add('common');
  for(let [k,cmds] of Object.entries(ops)){
   if(!dirs.has(k.split('/')[0]))continue;
   let actor='';
   for(let a of cmds){
    if(a[0]===19&&typeof a[1]==='string')actor=norm(a[1]);
    if(a[0]===26&&a[1]==='SET_USESCRIPT'&&actor&&ops[norm(a[2])])add('s'+norm(a[2]),'a'+actor);
    if(a[0]===32&&typeof a[1]==='string')add('s'+norm(a[1]),'s'+k);
    if(a[0]===30&&typeof a[1]==='string')add('n'+norm(a[1]),'s'+k);
    if(a[0]===26&&/SCRIPT$/i.test(a[1])&&ops[norm(a[2])])add('s'+norm(a[2]),'s'+k);
   }
  }
  const points=new Map(),spawn=es.find(e=>e.classname==='info_player_start')?.pos||[0,0,0];
  function addGoal(e,kind,key,path){
   if(!e.pos||!e.pos.every(Number.isFinite))return;
   if(!points.has(e.id))points.set(e.id,{id:e.id,kind,entity:e.classname,flags:+e.spawnflags||0,name:e.targetname||e.script_targetname||'',pos:e.pos,min:e.min||e.pos,max:e.max||e.pos,links:{}});
   points.get(e.id).links[key]=path;
  }
  for(const s of scenes){
   const queue=[['s'+s.script]],visited=new Set(),links=[];
   for(let path of queue){
    const k=path.at(-1);if(visited.has(k)||path.length>16)continue;visited.add(k);
    if(k[0]==='e'){
     const e=es[+k.slice(1)],kind=e.classname;
     if(kind==='info_player_start'||kind==='worldspawn')continue;
     const touch=/^trigger_(?:once|multiple|always|counter)$/.test(kind)&&e.min;
     const button=/^func_button$/.test(kind)||kind==='misc_model_breakable'&&(e.usescript||e.target);
     const door=/^func_door/.test(kind)&&e.min&&!e.targetname;
     const attack=kind==='func_breakable'&&e.min;
     if(touch||button||door||attack){
      links.push({e,path,kind:attack?'breakable':button?'use':door?'door':(+e.spawnflags&4)?'touch-use':'touch'});
      continue;
     }
    }
    for(let v of edges.get(k)||[])queue.push([...path,v]);
   }
   const entry=s.mode==='entry';
   for(const pc of s.sites){
    const key=s.script+'#'+pc,no=sites.length+1,signature=offset[key];
    if(!signature||seen.has(key))throw Error(key);seen.add(key);
    sites.push({no,map,key,script:s.script,pc,mode:s.mode,entities:links.map(x=>x.e.id),bindings:s.bindings.map(b=>b.id)});
    sign.push([...signature,no]);
   }
   if(!entry&&s.mode!=='alternate')for(let {e,kind,path} of links)addGoal(e,kind,s.script,path);
  }
  for(const [id,target,reason,kind='touch'] of support[map]||[]){
   const e=es[id];
   if(!e?.min||(e.target||e.message)!==target||points.has(id))throw Error('Check prerequisite in '+map+' #'+id);
   addGoal(e,kind,'support',[target]);
   const item=points.get(id);
   item.links={};item.support=reason;
  }
  let list=[...points.values()];
  for(let e of list)e.d=cost(e.pos,spawn);
  let sorted=[];
  for(let id of order[map]||[]){const e=points.get(id);if(e)sorted.push(e)}
  let last=sorted.at(-1)?.pos||spawn;
  while(sorted.length<list.length){
   let a=list.filter(e=>!sorted.includes(e)).sort((a,b)=>cost(a.pos,last)-cost(b.pos,last)||a.id-b.id)[0];
   sorted.push(a);last=a.pos;
  }
  out[map]=sorted;
  goals[map]=sorted.map(e=>[e.id,({use:1,'touch-use':2,door:3,breakable:4,location:5,encounter:6})[e.kind]||0,...e.min.map(Math.floor),...e.max.map(Math.ceil)]);
  // The Reborn first has line of sight near the last door.
  if(map==='vjun3')for(const q of goals[map])if(q[0]===918)q[1]=6;
  // The door beyond the saber droid stays locked until droiddeath runs.
  if(map==='yavin2'){
   const gate=es[774],fight=goals[map].find(q=>q[0]===126);
   if(gate?.npc_target!=='run_droiddeath'||gate?.npc_targetname!=='npc_saberdroid'||es[126]?.target!=='t535'||es[121]?.targetname!=='t538'||!fight)throw Error('Yavin droid encounter changed');
   fight[1]=8;
  }
  const inside={hoth3:1324,vjun2:180,t1_sour:1075};
  for(const q of goals[map])if(q[0]===inside[map]&&q[1]===0)q[1]=5;
  console.log(map,scenes.length,sorted.map(e=>e.id+':'+e.kind[0]).join(' '));
 }
 if(seen.size!==Object.keys(offset).length||new Set(sign.map(r=>r.slice(0,3).join('/'))).size!==sign.length)throw Error('Missing or ambiguous camera site');
 const pathCuts=index?JSON.parse(fs.readFileSync(index,'utf8')):undefined;
 write('inputs.json',goals);write('trigger-plan.json',{sites,points:out,pathCuts});
 fs.writeFileSync(p.join(dir,'site-lookup.h'),'static const unsigned qaSites[][4]={\n'+sign.map(a=>'{'+a.map(v=>v+'u').join(',')+'}').join(',\n')+'\n};\n');
 console.log(maps.length,'maps',sites.length,'camera sites',Object.values(goals).flat().length,'destinations');
}
module.exports={plan};
if(require.main===module)plan(process.argv[2],process.argv[3]);
