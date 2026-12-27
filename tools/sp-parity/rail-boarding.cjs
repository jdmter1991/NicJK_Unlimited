'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
function boarding(log){
 const shot=log.split('QA_SITE 20;');
 assert.equal(shot.length,2,'Need one boarding shot');
 const t=shot[1].split('QA_SITE ')[0],start=+t.match(/\[(\d+)\]/)[1];
 const cue=re=>{
  const m=Array.from(t.matchAll(re));assert.equal(m.length,1,re.source);
  return {id:m[0][1],ms:+m[0][2]-start};
 };
 const a=cue(/^DEBUG: npc_boarder1\((\d+)\): set\( "SET_NAVGOAL", "boarderNav1" \); \[(\d+)\]/gmi);
 const b=cue(/^DEBUG: npc_boarder1\((\d+)\): set\( "SET_NAVGOAL", "boarderNav2" \); \[(\d+)\]/gmi);
 const c=cue(/^DEBUG: npc_boarder1\((\d+)\): signal\( "introCam5" \); \[(\d+)\]/gmi);
 assert(a.id===b.id&&b.id===c.id&&a.ms<b.ms&&b.ms<c.ms);
 const wait=t.match(/^DEBUG: introRunner\((\d+)\): waitsignal\("introCam5"\); \[(\d+)\]/mi);
 assert(wait&&+wait[2]-start<=a.ms);
 const next=t.slice(wait.index+wait[0].length).match(/^DEBUG: introRunner\((\d+)\): camera\( MOVE, .*; \[(\d+)\]/mi);
 assert(next&&next[1]===wait[1]&&+next[2]-start>=c.ms,'No matching camera move');
 return {start:a.ms,first:b.ms-a.ms,second:c.ms-b.ms,signal:c.ms,move:+next[2]-start};
}
function read(root,side){
 const dir=path.join(root,side);
 const a=fs.readFileSync(path.join(dir,'attempts.jsonl'),'utf8').trim().split(/\r?\n/).map(JSON.parse).filter(q=>q.map==='t1_rail');
 assert.equal(a.length,1);assert(a[0].profile&&a[0].starts>=1&&a[0].stops>=1&&a[0].side===side);
 return boarding(fs.readFileSync(path.join(dir,'step-'+a[0].idx+'.log'),'utf8'));
}
module.exports={boarding,read};
if(require.main===module)for(const dir of process.argv.slice(2)){
 const a=read(dir,'sp'),b=read(dir,'nic');
 console.log(dir,a,b,'camera delta',b.move-a.move);
}
