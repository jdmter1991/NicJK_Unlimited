// Route seeds use local BSP entity indices and coordinates. An index is
// ONLY a navigation destination, never an entity to fire or manipulate.
const fs=require('node:fs'),{entities}=require('./speed-entities.cjs');
const use=id=>({id,mode:1,ms:1400,range:45}),hit=id=>({id,mode:2,ms:1500,range:66});
const routes={
 yavin1:[],academy1:[],academy2:[],academy3:[],academy4:[],academy5:[],academy6:[],t1_inter:[],
 yavin1b:[[488,-4312,180],[1124,-3648,244,62,2,5200],[1180,-3380,193],[164,-3188,260,116,7,12000],[144,-3400,345,102,7,6000],43,146,220,[-1260,1884,440,59,3,200],[-1552,1672,508,62,2,7500],204,210,318,[-288,4456,360,112,7,11000],[56,4360,350,125,7,13000],[552,4008,316,68,7,10000]],
 yavin2:[136,75,[786,-5440,104,75,7,4200],[348,-5440,70,100,7,95000],749,134,732,[-1408,-5200,28,40,0,0],[-1408,-4630,24,90,9,0],132,649,hit(758),126,121,112,118,hit(586),41,760,160,175],
 t1_danger:[282,242,280,251,hit(325),298,278,249,297],
 t1_fatal:[688,use(518),use(511),use(304),use(1126),687,use(830),41,30,145],
 t1_rail:[155,30,71,69,149,8,use(687),hit(55),841,61,59,[23280,0,240,64,1,1600]],
 t1_sour:[[5119,-1748,132],1407,use(764),use(765),[4796,-4004,236,96,7,9000]],
 t1_surprise:[72,439,use(1100),457,[6592,-5072,544,100,7,7000]],
 hoth2:[230,use(1260),[6480,-3456,1444,50,1,1600],use(491),228,use(1007),1497],
 hoth3:[854,use(1012),350,[7104,572,-26],use(1243),1267,[8481,-1663,-124,112,7,19000]],
 t2_dpred:[[-1728,-3264,148],[-492,128,28],[672,-2816,32],use(596),636,[2000,-1776,640],[1056,64,672],[3074,-1648,56,95,7,15000]],
 t2_rancor:[48,use(1593),[-1484,4088,1536],use(1378),use(1387),use(1394),266],
 t2_rogue:[148,use(516),[1896,2208,736,80,7,14000]],
 t2_trip:[605,629,626,220,275],
 t2_wedge:[5,use(58),1300,417,1302,256,use(561),1303,use(1025),1299,1296],
 vjun1:[1053,use(1065),926,[3908,6012,720],[5960,4352,892],956],
 vjun2:[[-335,431,242],use(1364),[1412,1724,256],381,380,use(820),use(1301)],
 vjun3:[299,use(521),298,use(490),[-10365,-1633,4030],[-10368,-1828,4030],[-10364,-2612,4024,132,7,45000]],
 t3_bounty:[1151,[-3194,-30,160,220,7,18000]],
 t3_byss:[164,use(737),use(5),use(624),use(183),use(725),use(727),use(729),use(182),[32,-248,340]],
 t3_hevil:[[1736,-324,-604],use(122),use(114),1045,use(110),80,81,82,83],
 t3_rift:[75,74,226,3],
 t3_stamp:[276,[-4266,-3648,84],[-7248,-4000,180],209,[-8042,-3152,460,100,1,1600]],
 taspir1:[77,use(1157),use(1146),use(505),76,use(1128),use(1135),365],
 taspir2:[[44,0,944],340,756,use(533),620,[-6772,1936,1760],335],
 kor1:[152,178,[-1256,-32,-3992],[192,-32,-3670],[992,-32,-3670],1052],
 kor2:[[9856,2672,-2392,110,7,22000],230,[14112,736,-2828,120,7,45000]]
};
function distance(a,b){return Math.hypot(a[0]-b[0],a[1]-b[1],1.7*(a[2]-b[2]))}
function build(raw,map){
 const es=entities(raw,map);
 const start=es.find(e=>e.classname==='info_player_start');
 const nodes=es.filter(e=>/^(?:waypoint(?:_navgoal|_small|_jump)?|path_corner)$/.test(e.classname)&&e.pos);
 const edges=nodes.map(e=>new Map()),link=(i,j,c)=>{if(i!==j&&(!edges[i].has(j)||edges[i].get(j)>c)){edges[i].set(j,c);edges[j].set(i,c)}};
 for(let i=0;i<nodes.length;i++){
  const a=nodes[i],names=Object.keys(a).filter(k=>/^target\d*$/.test(k)).map(k=>a[k]);
  for(let j=0;j<nodes.length;j++){
   const b=nodes[j];if(i===j)continue;
   const d=distance(a.pos,b.pos);
   if(names.includes(b.targetname))link(i,j,d);
   else if(d<255)link(i,j,d*2.7+140);
  }
 }
 // Join disconnected regions at the shortest weighted gap. These edges
 // remain speculative until player movement actually traverses them.
 let connected=new Set();
 if(nodes.length)connected.add(0);
 while(connected.size<nodes.length){
  for(const i of connected)for(const j of edges[i].keys())connected.add(j);
  if(connected.size===nodes.length)break;
  let gap=Infinity,a,b;
  for(let i of connected)for(let j=0;j<nodes.length;j++)if(!connected.has(j)){
   let d=distance(nodes[i].pos,nodes[j].pos);
   if(d<gap){a=i;b=j;gap=d}
  }
  link(a,b,700+gap*4);
 }
 function path(a,b){
  if(distance(a,b)<240||!nodes.length)return [];
  const cost=nodes.map(q=>distance(a,q.pos)*4),via=nodes.map(()=>-1),seen=new Set();
  for(let k=0;k<nodes.length;k++){
   let i=-1;
   for(let j=0;j<nodes.length;j++)if(!seen.has(j)&&(i===-1||cost[j]<cost[i]))i=j;
   seen.add(i);
   for(let [j,w] of edges[i])if(cost[j]>cost[i]+w){cost[j]=cost[i]+w;via[j]=i}
  }
  let end=-1,min=distance(a,b)*4.1;
  for(let i=0;i<nodes.length;i++){
   let d=cost[i]+4*distance(nodes[i].pos,b);
   if(d<min){end=i;min=d}
  }
  const route=[];
  while(end>=0){route.unshift(nodes[end].pos);end=via[end]}
  return route.filter(v=>distance(v,a)>85&&distance(v,b)>85);
 }
 const out=[];let current=start.pos;
 for(let goal of routes[map]){
  let dst;
  if(Array.isArray(goal))dst=goal;
  else{
   let e=es[goal.id??goal];
   if(!e?.pos)throw Error(map+' goal '+JSON.stringify(goal));
   const [x,y,z]=e.pos;
   dst=[x,y,e.min&&e.max[2]-e.min[2]>240?Math.round(e.min[2]+40):z,goal.range||60,goal.mode||0,goal.ms||0];
  }
  for(const v of path(current,dst))out.push([...v,65,8,0]);
  out.push(dst);current=dst;
 }
 if(out.length>=512)throw Error(map+' too long');
 return out;
}
module.exports={routes,build};
if(require.main===module){
 let [rawFile,output]=process.argv.slice(2),raw=JSON.parse(fs.readFileSync(rawFile));
 const plans={};
 for(let m in routes){plans[m]=build(raw,m);console.log(m,plans[m].length)}
 fs.writeFileSync(output,JSON.stringify(plans,null,1));
}
