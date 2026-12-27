const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const [ref,test,out]=process.argv.slice(2);
assert(!fs.existsSync(out));
const get=f=>fs.readFileSync(f,'utf8');
for(const f of ['inputs.json','trigger-plan.json'])assert.deepEqual(JSON.parse(get(path.join(ref,f))),JSON.parse(get(path.join(test,f))));
const src={sp:ref,nic:test};
const [a,b]=Object.entries(src).map(([side,d])=>JSON.parse(get(path.join(d,side,'attempts.jsonl'))));
for(const k of ['skill','speed','map','idx','total'])assert.equal(a[k],b[k],k);
assert(a.profile&&b.profile);
fs.mkdirSync(out,{recursive:true});
for(const f of ['inputs.json','trigger-plan.json'])fs.copyFileSync(path.join(ref,f),path.join(out,f));
for(const [side,d] of Object.entries(src)){
 fs.mkdirSync(path.join(out,side));
 for(const f of ['attempts.jsonl','step-0.log','inputs-0.txt'])fs.copyFileSync(path.join(d,side,f),path.join(out,side,f));
}
fs.writeFileSync(path.join(out,'sources.json'),JSON.stringify(src));
console.log(out,a.map,a.starts,b.starts)
