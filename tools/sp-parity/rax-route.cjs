// Optional ordinary combat routes for T2_Dpred. Validate all map references
// before emitting approach boxes. The inputs only move and press buttons.
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const {entities}=require('./speed-entities.cjs');
const map='t2_dpred';
function prepare(raw,inventory,inputs,mode){
 const bsp=entities(raw,map),points=inventory.points[map];
 const route=[];
 function authored(id,kind){
  const q=inputs[map].find(a=>a[0]===id);
  assert(q&&q.length===8&&bsp[id].classname==='trigger_once');
  assert.equal(bsp[id].target,id===207?'rax2_fleescript':id===2029?'amb2':'end_intro_script');
  route.push([id,kind,...q.slice(2)]);
 }
 function approach(id,cls,pos,bounds,actor=''){
  const e=bsp[id];
  assert.equal(e.classname,cls);assert.deepEqual(e.pos,pos);
  if(actor)assert.equal(e.npc_targetname,actor);
  const point={id,entity:cls,flags:+e.spawnflags||0,name:actor,pos,min:pos,max:pos,links:{},support:actor?'Rax fight':'Weapon pickup',kind:actor?'encounter':'touch'};
  const old=points.find(p=>p.id===id);
  if(old)assert.deepEqual(old,point);else points.push(point);
  route.push([id,actor?6:0,...bounds]);
 }
 assert(['retreat','fight','finale'].includes(mode));
 approach(1938,'misc_model_gun_rack',[-1778,-4346,30],[-1792,-4345,1,-1765,-4318,64]);
 if(mode!=='retreat'){
  approach(250,'misc_model_ammo_rack',[-2022,-4346,30],[-2036,-4345,1,-2009,-4318,64]);
  approach(1939,'misc_model_ammo_rack',[-2062,-4346,30],[-2076,-4345,1,-2049,-4318,64]);
 }
 if(mode==='finale'){
  authored(2014,0);
  approach(2003,'npc_rax',[-878,318,536],[3012,-3520,884,3140,-3460,960],'npc_rax');
 }else{
  authored(2029,mode==='retreat'?5:0);
  if(mode==='retreat')authored(207,5);
  else approach(213,'npc_rax',[2492,-1060,828],[2320,-1090,798,2364,-1050,866],'rax2');
 }
 inputs[map]=route;inventory.raxRoute=mode;
 return {inventory,inputs};
}
module.exports={prepare};
if(require.main===module){
 const [dir,mode]=process.argv.slice(2);
 const file=n=>path.join(dir,n+'.json'),read=n=>JSON.parse(fs.readFileSync(file(n),'utf8'));
 const {inventory,inputs}=prepare(read('route-raw'),read('trigger-plan'),read('inputs'),mode);
 fs.writeFileSync(file('trigger-plan'),JSON.stringify(inventory,null,1));
 fs.writeFileSync(file('inputs'),JSON.stringify(inputs,null,1));
 console.log(map,mode,inputs[map].map(q=>q[0]).join(' '));
}
