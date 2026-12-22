const assert=require('node:assert/strict'),fs=require('node:fs'),path=require('node:path');
const {events,compare,byActor,report}=require('./speed-report.cjs');
const {routes}=require('./speed-plan.cjs');
const sample='DEBUG: Player(0): camera( ENABLE ); [1350]\nDEBUG: Luke(1): sound("CHAN_VOICE", "test"); [3050]\nDEBUG: Player(0): camera( DISABLE ); [5400]\n';
let a=events(sample),b=events(sample.replace('Luke(1)','luke(900)').replace('[1350]','[1850]'));
assert.equal(a.camera.length,2);
assert.equal(compare(a.camera,b.camera).peak,500);
assert.equal(compare(a.voice,b.voice).peak,500);
assert.equal(compare(a.voice,b.voice).verified,true);
assert.equal(compare([],[]).verified,false);
assert.equal(compare(a.camera,b.camera.slice(0,1)).first,2);
assert.equal(compare(a.voice,events(sample.replace('Luke','Rosh')).voice).first,1);
assert.deepEqual(byActor(a.voice,b.voice),[]);
assert.equal(Object.keys(routes).length,34);
assert.equal(Object.values(routes).filter(x=>x.length).length,26);
const driver=fs.readFileSync(path.join(__dirname,'speed-drive.cjs'),'utf8');
assert(!/\b(?:runscript|setviewpos|noclip|give|god|kill|skippingCinematic)\b/i.test(driver.replace('process.kill(Number(pid),0)','')));
const mock=fs.mkdtempSync(path.join(process.env.TEMP||'.','speed-check-'));
try{
 for(let side of ['sp','nic']){
  const d=path.join(mock,side);fs.mkdirSync(d);
  const rec={idx:0,map:'demo',status:'exit-trigger',exit:'next',exitTime:5400,loaded:10,frames:25,first:1050,profile:true,fixed:'50',scale:'1',speed:6,issues:[]};
  const write=(a,s)=>{fs.writeFileSync(path.join(d,'attempts.jsonl'),JSON.stringify(a));fs.writeFileSync(path.join(d,'step-0.log'),s)};
  write(rec, 'SPEED_LOAD demo 1000 0\n'+sample+'DEBUG: t2(9): use( "end_level" ); [6200]\n'+(side==='sp'?'SPEED_EXIT demo 5400 next\n':''));
 }
 const run=()=>report(path.join(mock,'report'),[mock])[0];
 assert.equal(run().both,false);
 fs.appendFileSync(path.join(mock,'nic','step-0.log'),'SPEED_EXIT maps/demo.bsp 5400 next\n');
 assert.equal(run().both,true);
 assert.deepEqual(run().times,[4850,4850]);
 const logFile=path.join(mock,'nic','step-0.log'),saved=fs.readFileSync(logFile,'utf8');
 for(const issue of ['SPEED_LOAD demo 800 0','DEBUG: NPC(5): set( "SET_MISSIONFAILED", "MISSIONFAILED_ROSH" ); [4450]']){
  fs.writeFileSync(logFile,issue+'\n'+saved);assert.equal(run().both,false);
 }
 fs.writeFileSync(logFile,saved);
 const idx=path.join(mock,'nic','attempts.jsonl');
 let item=JSON.parse(fs.readFileSync(idx));
 for(let change of [{profile:false},{exit:'wrong'},{status:'blocked'},{status:'death'},{status:'client-exit'},{scale:'4'}]){
  fs.writeFileSync(idx,JSON.stringify({...item,...change}));assert.equal(run().both,false);
 }
 console.log('Speed report and route inventory checks passed.');
}finally{
 for(const d of ['sp','nic','report']){
  const tmp=path.join(mock,d);if(!fs.existsSync(tmp))continue;
  for(let f of fs.readdirSync(tmp))fs.unlinkSync(path.join(tmp,f));fs.rmdirSync(tmp);
 }
 fs.rmdirSync(mock);
}
