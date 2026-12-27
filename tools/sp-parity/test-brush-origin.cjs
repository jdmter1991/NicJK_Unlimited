// Pass route-raw.json from the extracted campaign maps.
const assert=require('node:assert/strict'),fs=require('node:fs');
const {entities}=require('./speed-entities.cjs');
const raw=JSON.parse(fs.readFileSync(process.argv[2],'utf8'));
let translated=0,unchanged=0,maps=0,triggers=0;
for(const key of Object.keys(raw)){
 let count=0;
 const md=Buffer.from(raw[key].models,'base64');
 for(const e of entities(raw,key)){
  if(!e.min)continue;
  const off=Number(e.model.slice(1))*40;
  const origin=(e.origin||'0 0 0').trim().split(/\s+/).map(Number);
  for(let i=0;i<3;i++){
   const lo=md.readFloatLE(off+4*i),hi=md.readFloatLE(off+12+4*i);
   assert(e.min[i]===lo+origin[i]&&e.max[i]===hi+origin[i]);
   assert(e.pos[i]===Math.round((lo+hi)/2+origin[i]));
  }
  if(origin.some(Boolean)){count++;if(e.classname.startsWith('trigger_'))triggers++;}
  else unchanged++;
 }
 if(count)maps++;
 translated+=count;
}
if(raw.t1_surprise){
 const cart=entities(raw,'t1_surprise').find(e=>e.model==='*71');
 assert.equal(cart.classname,'func_door');
 assert.deepEqual(cart.pos,[1946,5396,405]);
 assert(cart.min[0]>1905&&cart.min[0]<1907&&cart.min[1]<5436&&cart.max[1]>5436);
}
console.log({translated,unchanged,maps,triggers});
