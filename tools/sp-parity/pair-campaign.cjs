// Join separately scheduled visible runs. Do not treat an interrupted
// attempt as a finished campaign or substitute a map from another run.
'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
function compareProfiles(a,b){
 const expected={model:'nicsithsidious_vanilla/default',sex:'male',saber:'saber_sidious_hd',second:'none'};
 for(const p of [a,b])if(p){
  for(const [k,v] of Object.entries(expected))assert.equal(p[k],v,'Unexpected '+k);
  for(const k of ['playerSha256','hiltSha256',...(p.animations==='configured'?['configSha256','humanoidSha256']:[])])
   assert.match(p[k],/^[0-9a-f]{64}$/i,'Invalid '+k);
 }
 if(a)assert.equal(a.animations,'stock','SP must use the stock reference');
 if(b)assert(['stock','configured'].includes(b.animations),'Unknown NicJK animation set');
 if(!a||!b)return 'legacy recording without both fingerprints';
 for(const k of ['playerSha256','hiltSha256'])assert.equal(a[k].toLowerCase(),b[k].toLowerCase(),'Mismatched '+k);
 return 'stock SP / '+b.animations+' NicJK';
}
function pair(sp,nic,out,partial=false){
 const files=[],generated=[];
 const read=(root,name)=>fs.readFileSync(path.join(root,name));
 for(const name of ['route-plan.json','trigger-plan.json','inputs.json']){
  assert(read(sp,name).equals(read(nic,name)),'Different '+name);
  files.push([path.join(sp,name),name]);
 }
 const roots=[path.join(sp,'sp'),path.join(nic,'nic')];
 const rows=roots.map(r=>read(r,'attempts.jsonl').toString('utf8').trim().split(/\r?\n/).map(JSON.parse));
 const count=Math.min(...rows.map(q=>q.length));
 assert(count>0);
 if(!partial)assert.equal(rows[0].length,rows[1].length,'Use --partial for a shared prefix only');
 const order=rows[0].slice(0,count).map(x=>x.map);
 for(let i=0;i<count;i++){
  const a=rows[0][i],b=rows[1][i];
  for(const key of ['idx','map','speed','requestedSkill','skill','chain','escort','fixed','scale'])
   assert.equal(a[key],b[key],'Different '+key+' at step '+i);
  assert.equal(a.idx,i);
  assert([0,1,2].includes(a.skill)&&a.skill===a.requestedSkill,'Unverified skill '+a.map);
  assert(a.profile&&b.profile&&!a.protectedRun&&!b.protectedRun&&!a.skipMode&&!b.skipMode,'Different or invalid profile');
  const input='inputs-'+i+'.txt';
  assert(read(roots[0],input).equals(read(roots[1],input)),'Different '+input);
  const logs=roots.map(r=>read(r,'step-'+i+'.log').toString('utf8'));
  if(a.map==='taspir2'||a.map==='kor2'){
   const choices=logs.map(t=>t.match(/\bQA_SITE (96|97|111|112);/)?.[1]);
   if(choices.every(Boolean))assert.equal(choices[0],choices[1],'Opposite branch choices');
  }
 }
 const profiles=roots.map(r=>fs.existsSync(path.join(r,'profile.json'))?JSON.parse(read(r,'profile.json')):null);
 const status={prefixOnly:rows.some(q=>q.length!==count),included:order,attempts:{},assets:compareProfiles(...profiles)};
 for(const [j,side] of ['sp','nic'].entries()){
  const root=roots[j];
  if(profiles[j])files.push([path.join(root,'profile.json'),side+'/profile.json']);
  for(const a of rows[j])assert.equal(a.side,side);
  status.attempts[side]=rows[j].map(({map,status})=>({map,status}));
  generated.push([side+'/attempts.jsonl',rows[j].slice(0,count).map(a=>JSON.stringify(a)).join('\n')+'\n']);
  for(const name of fs.readdirSync(root)){
   const part=/^(?:step-(\d+)\.log|inputs-(\d+)\.txt)$/.exec(name);
   if(part?Number(part[1]??part[2])<count:/^(?:clients\.jsonl|process\.log|raw-\d+-\d+\.gz)$/.test(name))
    files.push([path.join(root,name),side+'/'+name]);
  }
 }
 fs.mkdirSync(out);
 for(const side of ['sp','nic'])fs.mkdirSync(path.join(out,side));
 for(const [from,to] of files)fs.copyFileSync(from,path.join(out,to),fs.constants.COPYFILE_EXCL);
 generated.push(['comparison.json',JSON.stringify(status,null,2)+'\n']);
 for(const [name,data] of generated)fs.writeFileSync(path.join(out,name),data,{flag:'wx'});
 return status;
}
module.exports={pair,compareProfiles};
if(require.main===module){
 const [sp,nic,out,flag]=process.argv.slice(2);
 assert(!flag||flag==='--partial');
 const status=pair(sp,nic,out,flag==='--partial');
 console.log(status.prefixOnly?'Shared prefix':'Shared route',status.included.join(', '));
}
