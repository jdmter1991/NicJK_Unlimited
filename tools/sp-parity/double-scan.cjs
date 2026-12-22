const fs=require('fs'),p=require('path'),z=require('zlib');
const [rolesFile,out,...dirs]=process.argv.slice(2),roles=JSON.parse(fs.readFileSync(rolesFile));
fs.mkdirSync(out,{recursive:true});
const dist=(a,b)=>Math.hypot(...a.map((v,i)=>v-b[i]));
function read(dir){
 let maps={};
 for(let f of fs.readdirSync(dir).filter(n=>/^raw-.*gz$/.test(n))){
 const raw=z.gunzipSync(fs.readFileSync(p.join(dir,f))).toString('latin1').replace(/^\d{4}-\d\d-\d\d \d\d:\d\d:\d\d /gm,'').replace(/\^[0-9]/g,'');
 for(let s of raw.split(/^SPEED_BEGIN_\d+\s*$/m)){
 let map=s.match(/^SPEED_FRAME (\w+)/m)?.[1];if(!roles[map]?.length)continue;
 let a=+s.match(/: camera\( ENABLE \); \[(\d+)\]/)?.[1],b=+s.match(/: camera\( DISABLE \); \[(\d+)\]/)?.[1];
 if(!a)continue;
 // On chained devmaps the server clock keeps running while the renderer
 // resets. Use the first rendered camera tick on both clients.
 const lens=+s.match(/^CAMPLENS (\d+)/m)?.[1];
 if(!lens)continue;
 const view=s.slice(s.indexOf('CAMPLENS ')).split(/: camera\( DISABLE \);/)[0];
 a=lens;
 if(maps[map])throw Error('Repeated map '+map);
 maps[map]={};
 fs.writeFileSync(p.join(out,p.basename(p.dirname(dir))+'-'+p.basename(dir)+'-'+map+'.log'),s.split('\n').filter(l=>/^(DEBUG: |CAMP(FRAME|LOOK|POSE|LENS))/.test(l)).join('\n'));
 for(let role of roles[map]){
 const id=s.match(new RegExp('DEBUG: '+role+'\\((\\d+)\\):','i'))?.[1];if(!id)continue;
 const frames=[...view.matchAll(/^CAMPFRAME (\d+) (\d+) .*?pos=([-\d.,]+) yaw=([-\d.]+)/gm)].filter(x=>x[2]===id&&x[1]>=a).map(x=>({t:x[1]-a,pos:x[3].split(',').map(Number),yaw:+x[4]}));
 if(!frames.length)continue;
 const first=frames[0],last=frames.at(-1),travel=Math.max(...frames.map(x=>dist(x.pos,first.pos)));
 maps[map][role]={first,last,travel,count:frames.length,closed:!!b};
 }
 }}
 return maps;
}
const [ref,...tests]=dirs.map(read);
for(let [i,test] of tests.entries()){
const rows=['map,role,spSamples,nicSamples,firstDistance,lastDistance,spTravel,nicTravel,firstTimeDelta,spClosed,nicClosed'];
for(let m in test)for(let role of roles[m]){
 const a=ref[m]?.[role],b=test[m][role];
 const row=[m,role,a?.count||0,b?.count||0];
 if(a&&b)row.push(...[dist(a.first.pos,b.first.pos),dist(a.last.pos,b.last.pos),a.travel,b.travel].map(x=>x.toFixed(2)),b.first.t-a.first.t,a.closed,b.closed);
 rows.push(row.join(','));
}
const tag=p.basename(p.dirname(dirs[i+1]));
fs.writeFileSync(p.join(out,tag+'.csv'),rows.join('\n')+'\n');
console.log(rows.join('\n'));
}
fs.writeFileSync(p.join(out,'positions.json'),JSON.stringify([ref,...tests],null,2));
