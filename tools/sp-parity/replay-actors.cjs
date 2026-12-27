// Recover actor samples from a compressed speedrun log without modifying
// the route or its verdicts. Normal step logs omit the high-volume pose data.
'use strict';
const fs=require('node:fs'),path=require('node:path'),zlib=require('node:zlib'),cp=require('node:child_process');
const assert=require('node:assert/strict'),{mapTime}=require('./route-clock.cjs');
function split(raw,include){
 const steps=[];
 let step,prelude=[];
 for(const line of raw.split(/\r?\n/)){
  const s=line.replace(/\^[0-9]/g,'').replace(/^\d{4}-\d\d-\d\d \d\d:\d\d:\d\d /,'').trim();
  // An automatic transition does not issue another SPEED_BEGIN. Spawn scripts
  // can run before the first user command that prints SPEED_LOAD.
  if(/^(?:SPEED_BEGIN_\d+|-+ (?:Server|Game) Initialization -+)$/.test(s)){
   step=undefined;prelude=[];continue;
  }
  const load=/^SPEED_LOAD (\w+) \d+ \d+$/.exec(s);
  if(load){step={map:load[1],lines:prelude};steps.push(step);prelude=[];}
  const normal=/^(?:CAMP[A-Z]+ |SPCLOCK |DEBUG: |INFO: \d+ Script scripts\/|SPEED_LOAD |SPEED_EXIT |SPEED_CREDITS |serverCommand: \d+ : kg2 )/.test(s);
  if((normal||include?.(s))&&!/[a-z]:[\\/]|\\Users\\/i.test(s))(step?step.lines:prelude).push(s);
 }
 return steps;
}
function sites(log){
 return Array.from(log.matchAll(/^DEBUG: .*?: QA_SITE (\d+); \[(\d+)\]/gm),m=>m[1]+'@'+m[2]);
}
function recordings(dir,side,include){
 assert(['sp','nic'].includes(side));
 const d=path.join(dir,side);
 const a=fs.readFileSync(path.join(d,'attempts.jsonl'),'utf8').trim().split(/\r?\n/).map(JSON.parse);
 // A partial pair retains the original archives, including maps beyond the
 // shared prefix. Admit those only if the pairing manifest identifies them.
 const fileName=path.join(dir,'comparison.json');
 const manifest=fs.existsSync(fileName)?JSON.parse(fs.readFileSync(fileName,'utf8')):null;
 const source=manifest?.prefixOnly?manifest.attempts[side]:a;
 if(manifest?.prefixOnly){
  assert.deepEqual(manifest.included,a.map(r=>r.map));
  assert.deepEqual(source.slice(0,a.length),a.map(({map,status})=>({map,status})));
 }
 const files=fs.readdirSync(d).filter(f=>/^raw-\d+-\d+\.gz$/.test(f)).sort((a,b)=>Number(a.split('-')[1])-Number(b.split('-')[1]));
 const parts=[];
 let processed=0;
 for(const file of files){
  const n=Number(file.split('-')[1]),steps=split(zlib.gunzipSync(fs.readFileSync(path.join(d,file))).toString('latin1'),include);
  if(!steps.length)continue;
  assert.equal(steps.length,n-processed,'Unexpected load count in '+file);
  for(const step of steps){
   const idx=processed++;
   assert.equal(source[idx]?.map,step.map,'Unrecognized map in '+file);
   if(idx>=a.length)continue;
   const r=a[idx];
   assert(r&&r.side===side&&r.idx===parts.length&&r.map===step.map,'Wrong map in '+file);
   const compact=fs.readFileSync(path.join(d,'step-'+r.idx+'.log'),'utf8'),found=sites(step.lines.join('\n'));
   assert.deepEqual(found,sites(compact),'Raw camera labels differ on '+r.map);
   const lines=side==='nic'?mapTime(step.lines):step.lines;
   const cam=lines.some(l=>l.includes(': camera( ENABLE )'));
   assert.equal(cam,!!r.starts,'Unexpected camera activity on '+r.map);
   parts.push({rec:{...r,cam,method:'entry',sourceArchive:file},data:lines.join('\n')+'\n'});
  }
 }
 assert.equal(parts.length,a.length,'Incomplete raw log collection');
 return parts;
}
function recover(dir,out){
 const parts=recordings(dir,'nic'),dest=path.join(out,'nic');
 fs.mkdirSync(out);fs.mkdirSync(dest);
 for(const {rec,data} of parts)fs.writeFileSync(path.join(dest,'step-'+rec.idx+'.log'),data,'latin1');
 fs.writeFileSync(path.join(dest,'attempts.jsonl'),parts.map(p=>JSON.stringify(p.rec)).join('\n')+'\n');
 for(const script of ['route-actors.cjs','route-poses.cjs'])cp.execFileSync(process.execPath,[path.join(__dirname,script),out],{windowsHide:true,stdio:'inherit'});
}
// STOP can arrive after the next devmap has already begun loading. Preserve
// the whole original separately. Only completed attempts belong in replays.
function stoppedPrefix(raw,rows,first){
 const end=rows.length;
 assert(first>=0&&first<=end);
 if(first===end)return '';
 const marker=new RegExp('^(?:\\d{4}-\\d\\d-\\d\\d \\d\\d:\\d\\d:\\d\\d )?(?:\\^[0-9])*SPEED_BEGIN_'+end+'\\s*$','m');
 const cut=raw.search(marker),prefix=cut<0?raw:raw.slice(0,cut);
 assert.deepEqual(split(prefix).map(s=>s.map),rows.slice(first).map(r=>r.map),'Stopped log does not match completed maps');
 return prefix;
}
function archiveStopped(out,log){
 if(!fs.existsSync(log))return;
 const results=path.join(out,'attempts.jsonl');
 const rows=fs.existsSync(results)?fs.readFileSync(results,'utf8').split(/\r?\n/).filter(Boolean).map(JSON.parse):[];
 const first=Math.max(0,...fs.readdirSync(out).filter(f=>/^raw-\d+-\d+\.gz$/.test(f)).map(f=>Number(f.split('-')[1])));
 const prefix=stoppedPrefix(fs.readFileSync(log,'latin1'),rows,first);
 const stamp=Date.now(),original=path.join(out,'stopped-'+stamp+'.log');
 if(fs.existsSync(original))throw Error('Stopped log already exists');
 if(prefix)fs.writeFileSync(path.join(out,'raw-'+rows.length+'-'+stamp+'.gz'),zlib.gzipSync(Buffer.from(prefix,'latin1'),{level:1}),{flag:'wx'});
 fs.renameSync(log,original);
}
module.exports={recordings,recover,sites,split,stoppedPrefix,archiveStopped};
if(require.main===module)recover(...process.argv.slice(2));
