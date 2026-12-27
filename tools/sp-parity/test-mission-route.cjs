// No game assets needed. Generate only the minimal fields used by the
// planner. When given a parsed stock folder, also exercise every map.
'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const {prepare,routes,validateTransitions}=require('./mission-route.cjs');
const {check}=require('./check-transitions.cjs');
const raw={},inventory={points:{}},inputs={};
for(const [map,goals] of Object.entries(routes)){
 const records=Array(Math.max(...goals.map(v=>v[0]))+1).fill('{}');
 for(const [id,,name,pos,target] of goals)records[id]='{"classname" "'+name+'" "origin" "'+pos.join(' ')+'" "target" "'+target+'"}';
 raw[map]={text:records.join('\n'),models:''};
 inventory.points[map]=[];inputs[map]=[];
}
const clone=v=>JSON.parse(JSON.stringify(v));
const bad=clone(raw),maps=Object.keys(raw);
bad[maps[1]].text=bad[maps[1]].text.replace('"classname" "','"$" "');
assert.throws(()=>prepare(bad,inventory,inputs),/changed class/);
assert.deepEqual(inventory.points[maps[0]],[]);assert.deepEqual(inputs[maps[0]],[]);
assert.throws(()=>prepare(raw,inventory,inputs,'__proto__'),/Unknown map/);
assert.throws(()=>prepare(raw,inventory,inputs,maps[0]+','+maps[0]),/Duplicate/);
prepare(raw,inventory,inputs);
const before=clone({inventory,inputs});prepare(raw,inventory,inputs);
assert.deepEqual({inventory,inputs},before);
for(const [map,goals] of Object.entries(routes)){
 assert.deepEqual(inputs[map].map(r=>r.slice(0,2)),goals.map(r=>r.slice(0,2)));
 assert(inputs[map].every(r=>r.length===8&&r.every(Number.isSafeInteger)));
}
const linked={a:{models:'',text:'{"classname" "target_level_change" "mapname" "b"}'},
 b:{models:'',text:'{"classname" "target_level_change" "mapname" "c"}'},c:{models:'',text:''}};
assert.deepEqual(validateTransitions(linked,'a,b,c'),['a','b','c']);
for(const order of ['b,a','a,c','a,a','a','a,b,d'])assert.throws(()=>validateTransitions(linked,order));
for(const side of ['sp','nic']){
 const order=['a','b','c'];
 const a=order.map((map,idx)=>({side,map,idx,chain:true,loaded:1,frames:25,profile:true,
  requestedSkill:0,skill:0,fixed:'50',scale:'1',speed:5,status:idx===2?'route-end':'exit-trigger',
  exit:order[idx+1],arrived:idx>0,from:order[idx-1]}));
 const pass=rows=>check(rows,side,order).every(r=>r.verified);
 assert(pass(a));assert(!pass(a.slice(0,2)));
 for(const change of [{profile:false},{from:'c'},{arrived:false},{frames:0},{skill:1},{protectedRun:true},
  {skipMode:'late'},{idx:0},{exit:'d'},{status:'client-exit'},{scale:'2'},{chain:false}]){
  const b=clone(a);Object.assign(b[1],change);assert(!pass(b),JSON.stringify(change));
 }
}

const menuRoutes=['yavin2,t1_sour','academy3,t2_rogue','academy5,t3_bounty','academy6,taspir1,taspir2,kor1,kor2'];
for(const side of ['sp','nic']){
 const m=['academy6','taspir1'],first={side,map:m[0],idx:0,chain:true,status:'exit-trigger',loaded:10,frames:25,
  profile:true,requestedSkill:0,skill:0,fixed:'50',scale:'1',speed:5,exit:m[1],menu:'+ingameWpnSelect',menuTime:81,
  ...(side==='nic'?{menuSaved:1}:{chosen:'taspir1'})};
 const second={...first,idx:1,map:m[1],from:m[0],arrived:true,status:'route-end'};
 const checkFirst=changes=>check([{...first,...changes},second],side,m)[0].verified;
 assert(checkFirst({}));
 for(const change of [{menu:''},{menuTime:null},{menu:'+ingameGotoTier'},{menuSaved:0,chosen:'kor2'}])assert(!checkFirst(change));
}
if(process.argv[2]){
 const read=f=>JSON.parse(fs.readFileSync(path.join(process.argv[2],f+'.json'),'utf8'));
 const actual=read('route-raw');
 for(const route of menuRoutes)validateTransitions(actual,route);
 for(const wrong of ['academy6,kor1','yavin2,t2_rogue','academy3,t3_bounty','academy5,t1_sour'])assert.throws(()=>validateTransitions(actual,wrong));
 for(const order of ['yavin1b,academy1,yavin2','hoth3,academy3','vjun2,vjun3,academy5','taspir2,kor1,kor2'])validateTransitions(actual,order);
 assert.throws(()=>validateTransitions(actual,'kor1,academy5'));
 const result=prepare(actual,read('trigger-plan'),read('inputs'));
 assert.equal(result.inventory.missionRoute.maps.length,maps.length);
}
console.log('Validated '+maps.length+' encounter routes, stock exit ordering and incomplete transition handling.');
