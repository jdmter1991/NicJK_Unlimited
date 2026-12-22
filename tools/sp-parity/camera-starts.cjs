// Make a local-only, disposable camera playback fixture from the installed game.
// An ENABLE is keyed by script and zero-based instruction index, never just by script name.
const fs=require('fs'),p=require('path'),crypto=require('crypto'),{parse}=require('./scene-parse.cjs');
const dir=process.argv[2],read=k=>JSON.parse(fs.readFileSync(p.join(dir,k+'.json')));
const plan=read('route-plan'),raw=read('scene-raw'),maps=read('route-raw'),ops={},blocks={},inventory=[],starts=[],all=new Set();
const names={57:'PAN',58:'ZOOM',59:'MOVE',60:'FADE',61:'PATH',62:'ENABLE',63:'DISABLE',64:'SHAKE',68:'FOLLOW'};
const out=p.join(dir,'overlay','scripts'),sha=b=>crypto.createHash('sha256').update(b).digest('hex');
function put(k,b){
 if(!/^[a-z0-9_./-]+$/i.test(k)||k.includes('..')||k.startsWith('/'))throw Error(k);
 const file=p.join(out,k+'.ibi');fs.mkdirSync(p.dirname(file),{recursive:true});fs.writeFileSync(file,b);
}
function word(n,f=false){let b=Buffer.alloc(4);f?b.writeFloatLE(n):b.writeInt32LE(n);return b}
function item(cmd,x){let f=typeof x==='number',v=f?word(x,true):Buffer.from(x+'\0');return Buffer.concat([word(cmd),word(1),Buffer.from([0]),word(f?6:4),word(v.length),v])}
const header=Buffer.concat([Buffer.from('IBI\0'),word(1.57,true)]),wait=x=>item(23,x),print=x=>item(29,x);
let disable;
for(const [file,data] of Object.entries(raw)){
 if(!file.endsWith('.ibi'))continue;
 const k=file.slice(8,-4),a=ops[k]=parse(data,blocks[k]=[]);
 for(const [pc,x] of a.entries())if(x[0]===35){
  if(!names[x[1]])throw Error(x);
  if(x[1]===62)all.add(k+'#'+pc);
  if(x[1]===63)disable=blocks[k][pc];
  inventory.push({script:k,pc,command:names[x[1]],args:x.slice(2),sha256:sha(blocks[k][pc])});
 }
 // Stub map gameplay in the disposable profile only. Never distribute the overlay.
 if(!k.startsWith('common/')&&/^[a-z0-9_./-]+$/.test(k))put(k,Buffer.concat([header,wait(1)]));
}
const seen=new Set(),norm=s=>String(s).toLowerCase().replace(/\\/g,'/').replace(/\.ibi$/,'');
for(const m of plan.maps){
 const entities=maps[m.map].text.toLowerCase().split('}').map(q=>Object.fromEntries([...q.matchAll(/"([^"]+)"\s*"([^"]*)"/g)].map(v=>v.slice(1))));
 const chunks=[header,wait(200)];
 for(const s of m.scenes)for(const pc of s.sites){
  const k=s.script,key=k+'#'+pc,id=starts.length+1,a=ops[k];
  if(!all.has(key)||seen.has(key))throw Error(key);seen.add(key);
  let start=pc,end=pc+1;
  while(start>0&&!(a[start-1][0]===35&&[62,63].includes(a[start-1][1])))start--;
  while(end<a.length&&!(a[end][0]===35&&[62,63].includes(a[end][1])))end++;
  const camera=(k,from,to)=>ops[k].slice(from,to).flatMap((x,j)=>x[0]===35&&[57,58,59,61,62,68].includes(x[1])?[{k,pc:from+j,x}]:[]);
  let before=camera(k,start,pc),after=camera(k,pc+1,end),helper='';
  if(![...before,...after].some(t=>[59,61].includes(t.x[1]))){
   for(const [cmd,name] of a.slice(pc+1,end)){
    const c=cmd===32?[norm(name)]:cmd===30?entities.filter(e=>e.targetname===norm(name)).flatMap(e=>[e.usescript,e.spawnscript,e.behaviorscript]):[];
    helper=c.find(q=>q&&q!==k&&ops[q]?.some(x=>x[0]===35&&[59,61].includes(x[1])))||'';
    if(helper){after.push(...camera(helper,0));break}
   }
  }
  const picked=[],have=new Map();
  for(const z of [...before,{k,pc,x:a[pc]},...after]){
   const [_,op]=z.x;
   if(op===62){if(z.k!==k||z.pc!==pc)break;picked.push(z);continue}
   if(op===68)break; // Actor tracking requires its real subject.
   if(op===61){picked.push(z);break}
   if(have.has(op)&&(z.x.at(-1)===0||have.get(op)>0)){
    if(op===58&&!have.has(59))continue;
    if(have.has(59)&&have.has(57))break;
    continue;
   }
   have.set(op,z.x.at(-1));picked.push(z);
  }
  if(!picked.some(z=>z.x[1]===62))throw Error('Missing start '+key);
  const tags=picked.filter(z=>z.x[2]===1111752704).map(z=>norm(z.x[3]));
  const missing=[...new Set(tags.filter(t=>!entities.some(e=>e.classname==='ref_tag'&&e.targetname===t)))];
  const shots=picked.map(z=>({script:z.k,pc:z.pc,op:names[z.x[1]],args:z.x.slice(2)}));
  const shot=shots.some(t=>t.op==='MOVE'||t.op==='PATH'),duration=shot?1700:550;
  starts.push({id,key,map:m.map,script:k,pc,mode:s.mode,helper,shot,duration,missing,shots});
  chunks.push(print('CAMQA_START_'+id),...picked.map(z=>blocks[z.k][z.pc]),wait(duration),disable,print('CAMQA_STOP_'+id),wait(250));
 }
 chunks.push(print('CAMQA_DONE_'+m.map));
 put('qa_cam/'+m.map,Buffer.concat(chunks));
}
if(all.size!==seen.size)throw Error('Unbound: '+[...all].filter(k=>!seen.has(k)));
for(const [name,data] of Object.entries({inventory,starts}))fs.writeFileSync(p.join(dir,name+'.json'),JSON.stringify(data,null,1));
console.log(Object.keys(ops).length,inventory.length,starts.length,starts.filter(s=>s.shot).length);
for(const s of starts)if(!s.shot||s.missing.length)console.log(s.key,s.missing);
console.log('delegates',starts.filter(s=>s.helper).map(s=>s.helper).join(' '));
