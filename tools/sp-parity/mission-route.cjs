// Optional Academy input routes. The numbers refer to the unmodified map's
// entity table. Coordinates override the approach box, never the map entity.
// Each row has an ID, input type, class, rounded center, target, and optional
// bounds. The recorder still captures failures, deaths and absent arrivals.
'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const {entities}=require('./speed-entities.cjs');
const routes={
 vjun3:[
  [367,14,"item_shield_lrg_instant",[-9948,772,3768],""],
  [216,14,"item_shield_lrg_instant",[-8284,-616,1236],""],
  [582,6,"trigger_once",[-10936,-816,4032],"t41"],
  [152,14,"item_medpak_instant",[-10628,-2240,4044],""],
  [154,14,"item_shield_lrg_instant",[-10108,-2240,4040],""],
  [153,14,"item_medpak_instant",[-10628,-2496,4044],""],
  [155,14,"item_shield_lrg_instant",[-10108,-2496,4040],""],
  [918,6,"trigger_once",[-10365,-1633,4108],"t55"],
  [87,0,"trigger_once",[-10368,-1828,4108],"lastdoor"]
 ],
 yavin1b:[
  [318,0,"trigger_once",[-1716,4612,820],"t396"],
  [200,6,"npc_stormtrooper",[-496,4488,528],"",[-675,4492,488,-600,4560,570]]
 ],
 yavin2:[
  [136,0,"trigger_multiple",[1888,-5248,64],"t530"],
  [73,5,"trigger_location",[1408,-5344,176],""],
  [649,0,"trigger_once",[-1408,-3296,160],"roshdroid1"],
  [126,8,"trigger_once",[-1400,-2944,160],"t535"],
  [121,0,"trigger_once",[-976,-860,84],"t537"],
  [160,0,"trigger_once",[-228,5344,64],"t527"]
 ],
 hoth3:[
  [1267,0,"trigger_once",[8480,-1406,-124],"t377"],
  [1337,0,"trigger_once",[8481,-1663,-124],"scr1"],
  [1268,6,"npc_alora",[8918,-2067,-164],"",[8760,-2070,-188,8880,-1960,-64]]
 ],
 t2_rogue:[
  [129,14,"ammo_thermal",[-1608,-1936,-64],""],
  [139,14,"item_shield_lrg_instant",[-3000,544,-508],""],
  [109,7,"trigger_multiple",[2844,2140,736],"ractoroomdoor"],
  [189,6,"npc_droid_assassin",[1976,2752,728],"",[1816,2440,668,2016,2560,782]]
 ],
 vjun2:[
  [180,5,"trigger_multiple",[-335,431,242],"t671"],
  [666,0,"trigger_once",[1412,1724,256],"t668"],
  [249,12,"func_static",[1162,809,272],"pump3"],
  [247,12,"func_static",[1224,1017,272],"pump2"],
  [246,12,"func_static",[1165,1236,272],"pump1"],
  [286,12,"func_static",[513,584,5696],"reflector_runner4"],
  [292,12,"func_static",[513,1463,5696],"reflector_runner1"],
  [289,12,"func_static",[73,1024,5696],"reflector_runner3"],
  [301,12,"func_static",[951,1024,5696],"reflector_runner"]
 ],
 t3_bounty:[
  [5,14,"item_shield_lrg_instant",[-3176,1112,80],""],
  [11,14,"item_shield_lrg_instant",[-192,-1520,24],""],
  [1692,2,"trigger_once",[-3286,-1169,61],"bomb1"],
  [1696,2,"trigger_once",[512,1900,361],"bomb2"],
  [1698,2,"trigger_once",[1448,620,26],"bomb3"],
  [1703,2,"trigger_once",[-504,-3232,137],"bomb4"],
  [238,14,"item_shield_lrg_instant",[-7888,-202,-254],""],
  [230,14,"item_medpak_instant",[-8580,-332,-364],""],
  [1163,2,"trigger_once",[-9736,-1552,25],"bomb5"],
  [1159,2,"trigger_once",[-7872,-468,-263],"bomb6"],
  [1155,2,"trigger_once",[-7764,1576,25],"bomb7"],
  [239,14,"item_shield_lrg_instant",[-9448,-1760,96],""],
  [251,14,"weapon_rocket_launcher",[1788,792,84],""],
  [257,14,"ammo_rockets",[644,1380,356],""],
  [27,14,"ammo_rockets",[-260,-3816,140],""],
  [14,14,"weapon_flechette",[-328,-3616,120],""],
  [20,14,"ammo_rockets",[-8596,-844,-240],""],
  [232,14,"ammo_rockets",[-8456,-940,-248],""],
  [237,14,"ammo_rockets",[-9918,-1908,56],""],
  [231,14,"ammo_rockets",[-8512,-308,-400],""],
  [17,14,"weapon_concussion_rifle",[-9424,-1840,96],""],
  [12,14,"ammo_metallic_bolts",[-720,-1904,16],""],
  [13,14,"ammo_metallic_bolts",[-744,-1904,16],""],
  [15,14,"ammo_powercell",[-7296,1376,96],""],
  [16,14,"ammo_powercell",[-8572,-824,-240],""],
  [240,14,"item_medpak_instant",[-7440,-520,-304],""],
  [1151,0,"trigger_once",[-3194,-30,160],"t43131142"],
  [1134,6,"npc_bobafett",[-3692,-263,498],"",[-3550,-122,0,-3280,120,560]]
 ],
 t3_rift:[
  [256,11,"func_door",[2146,2728,-2036],"t780"],
  [257,11,"func_door",[2654,2728,-2036],"t780"],
  [745,5,"trigger_once",[2400,400,-1168],"f6"],
  [207,7,"trigger_once",[1892,-2098,-2876],"endscript"]
 ],
 t3_stamp:[
  [277,14,"item_shield_lrg_instant",[1384,128,452],""],
  [237,13,"trigger_multiple",[1380,608,128],"locked",[866,-532,48,930,-468,160]],
  [158,14,"item_medpak_instant",[1712,-3296,96],""],
  [374,13,"target_scriptrunner",[1152,-3456,148],"",[872,-2928,48,936,-2864,160]],
  [225,13,"trigger_once",[-192,-2848,448],"bd1_cultists",[-382,-3132,48,-318,-3068,160]],
  [278,14,"item_shield_sm_instant",[-1440,-1948,164],""],
  [276,13,"trigger_once",[-1264,-3104,128],"t972",[-1332,-3136,48,-1268,-3072,160]],
  [368,13,"target_scriptrunner",[-2112,-3328,660],"",[-2464,-3360,48,-2400,-3296,160]],
  [227,13,"trigger_once",[-3704,-1380,448],"bd2_reborn",[-3742,-2442,48,-3678,-2378,160]],
  [377,13,"trigger_once",[-3800,-1188,448],"beast_door_2",[-3752,-1208,48,-3688,-1144,160]],
  [473,13,"trigger_once",[-3456,112,720],"wu2",[-3552,132,48,-3488,196,160]],
  [215,14,"item_shield_lrg_instant",[-4860,1360,548],""],
  [216,14,"item_medpak_instant",[-4892,1364,548],""],
  [356,13,"trigger_once",[-3824,1080,352],"cultists",[-3682,1008,48,-3618,1072,160]],
  [469,13,"trigger_once",[-4096,1096,352],"ambush_d",[-4272,1064,48,-4208,1128,160]],
  [217,13,"trigger_once",[-4880,1348,576],"sec",[-4762,412,48,-4698,476,160]],
  [457,13,"target_scriptrunner",[-4552,680,388],"",[-4592,-1628,48,-4528,-1564,160]],
  [464,13,"trigger_once",[-4668,-3312,648],"reborn",[-4682,-3152,48,-4618,-3088,160]],
  [242,1,"misc_model_breakable",[-4266,-3648,84],""],
  [362,13,"target_scriptrunner",[-5024,-3712,660],"",[-5572,-3412,124,-5508,-3348,236]],
  [360,13,"target_scriptrunner",[-6880,-3712,660],"",[-6976,-3332,48,-6912,-3268,160]],
  [241,1,"misc_model_breakable",[-7168,-4118,84],""],
  [538,13,"trigger_location",[-7616,-1488,416],"",[-7648,-2784,98,-7584,-2720,210]],
  [240,1,"misc_model_breakable",[-8042,-3152,460],""]
 ],
 taspir2:[
  [811,14,"item_shield_lrg_instant",[992,388,220],""],
  [513,14,"item_shield_sm_instant",[76,1052,928],""],
  [1214,0,"trigger_once",[868,0,704],"t439"],
  [1215,0,"trigger_once",[44,0,944],"t440"],
  [512,14,"item_medpak_instant",[56,1072,928],""],
  [465,0,"trigger_once",[-6448,1788,1776],"spawn_talk2_guys"],
  [621,0,"trigger_once",[-6772,1936,1760],"t920"],
  [365,0,"trigger_once",[1488,0,-32],"t446"],
  [756,0,"trigger_once",[2080,0,740],"run_tauntingalora3"],
  [335,0,"trigger_once",[-3804,488,1216],"run_pre_taunt4"],
  [890,14,"item_shield_lrg_instant",[2096,1012,1156],""],
  [899,14,"item_shield_lrg_instant",[-2520,-12,1300],""],
  [633,14,"item_medpak_instant",[-5952,1760,1508],""],
  [632,14,"item_shield_lrg_instant",[-5952,1728,1508],""],
  [143,14,"item_medpak_instant",[-6400,-888,2400],""],
  [144,14,"item_shield_lrg_instant",[-6400,-992,2396],""],
  [142,14,"item_medpak_instant",[-6400,-1096,2400],""],
  [1218,0,"trigger_once",[-7648,1224,2536],"fakeplayer1"]
 ],
 kor2:[
  [360,0,"trigger_once",[9856,2672,-2392],"squad3"],
  [232,14,"item_shield_lrg_instant",[14852,-504,-2972],""],
  [231,14,"item_medpak_instant",[14852,-284,-2972],""],
  [234,14,"item_shield_lrg_instant",[14852,-1632,-2908],""],
  [236,14,"item_shield_lrg_instant",[13380,-1640,-2972],""],
  [238,14,"item_shield_lrg_instant",[13380,-496,-2908],""],
  [331,0,"trigger_once",[14112,576,-2912],"t863"]
 ],
 t1_sour:[
  [1075,5,"trigger_once",[5119,-1748,132],"lose_chewie_script"],
  [555,0,"trigger_once",[9240,-1712,144],"t386"],
  [556,0,"trigger_once",[9605,-1756,88],"t384"],
  [544,0,"trigger_once",[7168,-4644,116],"t396"]
 ],
 taspir1:[
  [86,1,"misc_model_breakable",[-1752,2456,200],""],
  [85,1,"misc_model_breakable",[-1832,2456,200],""],
  [78,1,"misc_model_breakable",[-2670,3584,204],""],
  [101,14,"item_shield_lrg_instant",[2608,-2784,676],""],
  [100,14,"item_medpak_instant",[2608,-2752,676],""],
  [365,0,"trigger_once",[-1792,3984,2752],"end_level"]
 ],
 kor1:[
  [1104,14,"item_shield_lrg_instant",[-4432,2320,-2044],""],
  [1107,14,"item_medpak_instant",[-416,728,-1276],""],
  [519,4,"func_breakable",[1456,0,-3640],"exitdoor_counter"],
  [520,4,"func_breakable",[1456,-64,-3640],"exitdoor_counter"],
  [174,14,"item_shield_lrg_instant",[-1112,96,-2772],""],
  [172,14,"item_medpak_instant",[-2448,496,-3916],""],
  [1052,0,"trigger_once",[1936,-32,-3104],"end_level"]
 ]
};
const version=2;
// One explicit menu handoff may precede a chain of ordinary level exits.
const menuLinks={
 yavin2:['+ingamegototier','t1_sour'],
 academy3:['+saberstylemenu','t2_rogue'],
 academy5:['+sabermenu','t3_bounty'],
 academy6:['+ingamewpnselect','taspir1']
};
function prepare(raw,inventory,inputs,which='all'){
 const maps=which==='all'?Object.keys(routes):which.split(',');
 assert.equal(new Set(maps).size,maps.length,'Duplicate map');
 const changes=[];
 for(const map of maps){
  assert(Object.hasOwn(inventory.points,map)&&Object.hasOwn(inputs,map),'Unknown map '+map);
  if(!Object.hasOwn(routes,map))continue;
  const bsp=entities(raw,map),points=inventory.points[map],steps=[],extra=[];
  const ids=new Set();
  for(const [id,kind,entity,pos,target,box] of routes[map]){
   const e=bsp[id],label=map+' entity '+id;
   assert(e&&e.classname===entity,label+' changed class');
   assert.equal(e.target||'',target,label+' changed target');
   assert.deepEqual(e.pos.map(Math.round),pos,label+' moved');
   assert(!ids.has(id),label+' duplicate');ids.add(id);
   const p=points.find(p=>p.id===id),min=e.min||e.pos,max=e.max||e.pos;
   if(p){
    assert.equal(p.entity,entity,label+' disagrees with inventory');
    assert.deepEqual(p.pos,e.pos,label+' differs from inventory position');
   }else{
    const type=[1,4,11,12].includes(kind)?'use':kind===6?'encounter':'touch';
    extra.push({id,entity,name:e.targetname||e.npc_targetname||'',flags:+e.spawnflags||0,pos:e.pos,min,max,links:{},support:'Mission prerequisite',kind:type});
   }
   const bounds=box||[...min.map(Math.floor),...max.map(Math.ceil)];
   assert(bounds.length===6&&bounds.every(Number.isSafeInteger)&&bounds.slice(0,3).every((v,i)=>v<=bounds[i+3]),label+' invalid approach');
   steps.push([id,kind,...bounds]);
  }
  changes.push({map,extra,steps});
 }
 // Do not partially apply a route if another selected map failed validation.
 for(const {map,extra,steps} of changes){
  inventory.points[map].push(...extra);inputs[map]=steps;
 }
 inventory.missionRoute={version,maps:changes.map(c=>c.map)};
 return {inventory,inputs};
}
function validateTransitions(raw,which){
 const maps=which.split(',');
 assert(maps.length>=2&&new Set(maps).size===maps.length,'Use a sequence of distinct levels');
 for(const [i,map] of maps.entries()){
  assert(Object.hasOwn(raw,map),'Unknown level '+map);
  if(!i)continue;
  const before=maps[i-1];
  const menu=i===1&&Object.hasOwn(menuLinks,before)&&menuLinks[before][1]===map?menuLinks[before][0]:null;
  assert(entities(raw,before).some(e=>e.classname==='target_level_change'&&
   (e.mapname===map||!!menu&&e.mapname===menu)),before+' has no direct exit or supported menu to '+map);
 }
 return maps;
}
function menuConfirmed(a){
 if(!a||!Object.hasOwn(menuLinks,a.map)||!a.chain||a.status!=='exit-trigger'||a.death||a.failure)return false;
 const [name,target]=menuLinks[a.map];
 return typeof a.menu==='string'&&a.menu.toLowerCase()===name&&Number.isFinite(a.menuTime)&&a.exit===target&&
  (a.side==='sp'?a.chosen===target:a.side==='nic'&&Number.isSafeInteger(a.menuSaved)&&a.menuSaved>0);
}
module.exports={prepare,routes,version,validateTransitions,menuLinks,menuConfirmed};
if(require.main===module){
 const [dir,which,extra='1',follow='0']=process.argv.slice(2);
 const file=n=>path.join(dir,n+'.json'),read=n=>JSON.parse(fs.readFileSync(file(n),'utf8'));
 const raw=read('route-raw'),inventory=read('trigger-plan'),inputs=read('inputs');
 if(follow==='1')inventory.transitions=validateTransitions(raw,which);
 if(extra==='1')prepare(raw,inventory,inputs,which);
 fs.writeFileSync(file('trigger-plan'),JSON.stringify(inventory,null,1));
 fs.writeFileSync(file('inputs'),JSON.stringify(inputs,null,1));
 console.log('Additional encounter inputs:',inventory.missionRoute?.maps.join(', ')||'none on these maps');
}
