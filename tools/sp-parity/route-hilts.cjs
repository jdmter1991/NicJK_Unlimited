// Check the selected hilt on each map and the weapon data NicJK actually renders.
const fs=require('node:fs'),path=require('node:path');
const src=path.resolve(process.argv[2]||'.'),out=path.join(src,'report');
const plan=JSON.parse(fs.readFileSync(process.argv[3]||path.join(src,'route-plan.json')));
const expected='saber_sidious_hd',model='models/weapons2/'+expected+'/saber_w.glm';
const rows=[['Engine','Map','Step','Actor','Entity','Primary','Secondary','Model','Samples','Attached samples','Review']];
let failures=0;
for(const side of ['sp','nic']){
 const dir=path.join(src,side),results=path.join(dir,'attempts.jsonl');
 if(!fs.existsSync(results))continue;
 const actors=new Map();
 for(const line of fs.readFileSync(results,'utf8').trim().split('\n').filter(Boolean)){
  const r=JSON.parse(line),file=path.join(dir,'step-'+r.idx+'.log');
  if(!r.ready||!fs.existsSync(file))continue;
  const log=fs.readFileSync(file,'latin1'),base=[side,r.map,r.idx];
  if(r.method==='entry'||/^Cvar mapname = /m.test(log)){
   actors.clear();actors.set('0','player');
   const main=log.match(/^Cvar (?:g_saber|saber1) = "([^"]*)"/m)?.[1];
   const off=log.match(/^Cvar (?:g_saber2|saber2) = "([^"]*)"/m)?.[1];
   const ok=main===expected&&(off===''||off==='none');
   if(!ok)failures++;
   rows.push([...base,'selection','',main??'',off??'','','','',ok?'selected':main?'inspect selection':'not recorded']);
  }
  if(side!=='nic')continue;
  const names=plan.maps.find(m=>m.map===r.map)?.playerDoubles||[];
  for(const [,name,id] of log.matchAll(/^DEBUG: ([\w.-]+)\((\d+)\):/gm)){
   if(names.includes(name.toLowerCase()))actors.set(id,name);
  }
  const found=new Map();
  for(const [,id,primary,glm,secondary,attached] of log.matchAll(/^CAMPHILT \d+ actor=(\d+) primary=(\S+) model=(\S+) secondary=(\S+) attached=([01])/gm)){
   if(!actors.has(id))continue;
   const key=[id,primary,glm,secondary].join('|');
   const item=found.get(key)||{id,primary,glm,secondary,n:0,attached:0};
   item.n++;item.attached+=Number(attached);found.set(key,item);
  }
  for(const a of found.values()){
   const ok=a.primary===expected&&a.glm.toLowerCase()===model&&a.secondary==='none';
   if(!ok)failures++;
   rows.push([...base,actors.get(a.id),a.id,a.primary,a.secondary,a.glm,a.n,a.attached,
    !ok?'inspect hilt':a.attached?'attached':'configured, no attachment sampled']);
  }
 }
}
fs.mkdirSync(out,{recursive:true});
function q(x){let s=String(x);if(/^[=@+-]/.test(s))s="'"+s;return '"'+s.replaceAll('"','""')+'"'}
fs.writeFileSync(path.join(out,'hilts.csv'),rows.map(r=>r.map(q).join(',')).join('\r\n')+'\r\n');
console.log(rows.length-1,'hilt checks,',failures,'missing or unexpected selections');
if(failures)process.exitCode=1;
