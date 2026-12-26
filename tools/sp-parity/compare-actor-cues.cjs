// Compare the visible effect of corresponding script assignments in two
// complete raw recordings. Keep this separate from route and clock verdicts.
'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const {recordings}=require('./replay-actors.cjs'),{csv}=require('./speed-report.cjs');
function animationNames(game){
 const shared=fs.readFileSync(path.join(game,'../qcommon/q_shared.h'),'latin1');
 const source=fs.readFileSync(path.join(game,'anims.h'),'latin1');
 assert(/^#define\s+BASE_SAVE_COMPAT\b/m.test(shared),'Expected a save-compatible OpenJK SP build');
 const text=source.replace(/#ifndef BASE_SAVE_COMPAT[^]*?#endif/g,'');
 const names=Array.from(text.matchAll(/^\s*(\w+)\s*,/gm),m=>m[1]);
 assert.equal(names[917],'BOTH_STAND2');assert.equal(names[1494],'BOTH_CIN_2');
 return names;
}
const xyz=s=>s.split(',').map(Number);
const norm=s=>s.toLowerCase().replace(/^set_/,'');
const parts=k=>k==='anim_both'?['anim_lower','anim_upper']:[k];
function gather(data,names){
 const cues=new Map(),sequence=new Map(),active=new Map(),visits=new Map();
 let site,pending,start,visit;
 function observe(sample){
  const actor=active.get(sample.id);
  if(!actor)return;
  for(const cue of new Set(actor.values())){
   if(sample.t<cue.time)continue;
   if(sample.type==='pose')cue.pose.push(sample);
   if(sample.type==='blade'&&cue.key==='saberactive')cue.blades.push(sample);
   if(sample.type==='body'&&sample.slots&&cue.key==='weapon')cue.hands.push(sample);
   if(sample.type==='body'&&cue.key.startsWith('anim_')){
    const ok=(actor.get('anim_lower')!==cue||sample.legs===cue.value)&&
             (actor.get('anim_upper')!==cue||sample.torso===cue.value);
    cue.body.push({...sample,ok});
   }
  }
 }
 for(const s of data.split(/\r?\n/)){
  const m=/^DEBUG: (.*?)\((\d+)\): (.*?); \[(\d+)\]$/.exec(s);
  if(m){
   const [,rawName,id,command,stamp]=m;
   if(command.startsWith('QA_SITE ')){pending={id,rawName,stamp,no:Number(command.slice(8))};continue;}
   if(command==='camera( ENABLE )'){
    assert(pending?.no&&pending.id===id&&pending.rawName===rawName&&pending.stamp===stamp,'Missing camera identity');
    site=pending.no;start=+stamp;active.clear();sequence.clear();
    visit=1+(visits.get(site)||0);visits.set(site,visit);
   }
   pending=null;
   if(command==='camera( DISABLE )'){site=null;active.clear();}
   if(!site)continue;
   const cue=/^set\( "SET_(ANIM_(?:BOTH|LOWER|UPPER)|LOOK_TARGET|SABERACTIVE|WEAPON)", "([^"]+)" \)$/i.exec(command);
   if(!cue)continue;
   const key=norm(cue[1]),actor=rawName.toLowerCase(),value=norm(cue[2]);
   const lane=actor+'/'+key,ordinal=1+(sequence.get(lane)||0);
   sequence.set(lane,ordinal);
   const item={site,visit,id,actor,key,value,ordinal,time:+stamp,at:+stamp-start,body:[],pose:[],blades:[],hands:[]};
   cues.set([site,visit,lane,ordinal].join('/'),item);
   if(!active.has(id))active.set(id,new Map());
   if(key==='weapon')active.get(id).delete('saberactive');
   if(key==='saberactive'&&/^(true|1)$/.test(value)&&active.get(id).get('weapon')?.value==='wp_none')
    active.get(id).delete('weapon');
   for(const part of parts(key))active.get(id).set(part,item);
   continue;
  }
  if(!site)continue;
  const frame=/^CAMPFRAME (\d+) (\d+) (\w+) \S+ (\w+) /.exec(s);
  if(frame){
   function anim(v){
    if(!/^id\d+$/.test(v))return norm(v);
    assert(names?.[+v.slice(2)],'Unknown animation index '+v);
    return norm(names[+v.slice(2)]);
   }
   const hand=/ wp=(\d+) slots=([01]{2})/.exec(s);
   if(active.has(frame[2]))observe({type:'body',t:+frame[1],id:frame[2],legs:anim(frame[3]),torso:anim(frame[4]),
    weapon:hand&&+hand[1],slots:hand?.[2]});
   continue;
  }
  const pose=/^CAMPPOSE (\d+) (\d+) eyes=([-\d.,]+) yaw=([-\d.]+) pitch=([-\d.]+) hand=([-\d.,]+)/.exec(s);
  if(pose){observe({type:'pose',t:+pose[1],id:pose[2],eye:xyz(pose[3]),yaw:+pose[4],pitch:+pose[5],hand:xyz(pose[6])});continue;}
  const blade=/^CAMPBLADE (\d+) actor=(\d+) state=(\d+) lengths=([-\d.]+),/.exec(s);
  if(blade)observe({type:'blade',t:+blade[1],id:blade[2],state:+blade[3],length:+blade[4]});
 }
 return cues;
}
function pair(a,b,track,limit=80){
 const pairs=[];let j=0;
 for(const n of b[track]){
  const t=n.t-b.time;
  while(j+1<a[track].length&&Math.abs(a[track][j+1].t-a.time-t)<Math.abs(a[track][j].t-a.time-t))j++;
  if(j===a[track].length)break;
  const r=a[track][j];
  if(Math.abs(r.t-a.time-t)<=limit){pairs.push([r,n]);j++;}
 }
 return pairs;
}
const dist=(a,b)=>Math.hypot(...a.map((v,i)=>v-b[i]));
const degrees=(a,b)=>Math.abs((a-b+540)%360-180);
const p90=(pairs,f)=>pairs.length?pairs.map(([s,n])=>f(s,n)).sort((a,b)=>a-b)[Math.ceil(.9*pairs.length)-1].toFixed(2):'';
function evidence(c){
 if(!c||!c.key.startsWith('anim_'))return '';
 const ms=c.body.find(m=>m.ok)?.t;
 if(ms!==undefined)return 'observed';
 if(c.body.length<2||c.body.at(-1).t-c.body[0].t<300)return 'insufficient';
 return 'other pose';
}
function compare(map,sp,nic){
 const rows=[];
 for(const id of new Set([...sp.keys(),...nic.keys()])){
  const a=sp.get(id),b=nic.get(id),c=a||b;
  const same=a&&b&&a.value===b.value;
  const matches=same?pair(a,b,'pose'):[],blade=same?pair(a,b,'blades'):[],body=same?pair(a,b,'body'):[];
  const time=x=>{const y=x?.body.find(m=>m.ok);return y?y.t-x.time:'';};
  const seen=x=>[...new Set((x?.body||[]).map(m=>m.legs===m.torso?m.legs:m.legs+'/'+m.torso))].join(' | ');
  const path=x=>(x?.blades||[]).filter(m=>m.t-x.time<=1200).map(m=>(m.t-x.time)+'='+m.length).join(' ');
  rows.push([map,c.site,c.visit,c.actor,c.key,c.ordinal,a?.value,b?.value,a?.at,b?.at,!b?'SP only':!a?'NicJK only':same?'same':'different',
   evidence(a),evidence(b),time(a),time(b),a?.body.length,b?.body.length,seen(a),seen(b),
   body.length,body.filter(([s,n])=>s.legs===n.legs&&s.torso===n.torso).length,
   matches.length,p90(matches,(s,n)=>dist(s.eye,n.eye)),p90(matches,(s,n)=>dist(s.hand,n.hand)),
   p90(matches,(s,n)=>degrees(s.yaw,n.yaw)),p90(matches,(s,n)=>degrees(s.pitch,n.pitch)),
   blade.length,p90(blade,(s,n)=>Math.abs(s.length-n.length)),path(a),path(b),
   ...[a,b].flatMap(x=>{
    const hands=(x?.hands||[]).filter(h=>h.t-x.time>=400);
    return [hands.length,hands.filter(h=>h.weapon===0&&h.slots==='00').length,
     [...new Set(hands.map(h=>h.weapon+' / '+h.slots))].join(' | ')];
   })]);
 }
 return rows;
}
function report(out,game,ref,test){
 const a=recordings(ref,'sp'),b=recordings(test,'nic'),names=animationNames(game),rows=[];
 assert.deepEqual(a.map(s=>s.rec.map),b.map(s=>s.rec.map));
 for(const [i,s] of a.entries()){
  const n=b[i];
  for(const key of ['speed','requestedSkill','skipMode','protectedRun','darkChoice','chain'])
   assert.equal(s.rec[key]||false,n.rec[key]||false,'Different '+key+' for '+s.rec.map);
  rows.push(...compare(s.rec.map,gather(s.data,names),gather(n.data)));
 }
 assert(rows.length,'No paired cue data');
 const header=['Map','Site','Visit','Actor','Control','Ordinal','SP value','NicJK value','SP ms','NicJK ms','Scripts',
  'SP pose','NicJK pose','SP first requested pose ms','NicJK first requested pose ms','SP samples','NicJK samples','SP animations','NicJK animations',
  'Paired body','Same legs and torso','Paired pose','Eye distance P90','Hand distance P90','Yaw difference P90','Pitch difference P90',
  'Paired blade','Blade difference P90','SP blade ms and length','NicJK blade ms and length',
  'SP hand samples','SP empty','SP weapon and slots','NicJK hand samples','NicJK empty','NicJK weapon and slots'];
 fs.writeFileSync(out,csv([header,...rows]));
 console.log(rows.length+' cues, '+rows.filter(r=>r[10]==='same').length+' same assignments, '+rows.filter(r=>r[11]==='observed'&&r[12]==='other pose').length+' observed only in SP with sufficient samples in NicJK');
}
module.exports={animationNames,gather,compare,pair,evidence};
if(require.main===module)report(...process.argv.slice(2));
