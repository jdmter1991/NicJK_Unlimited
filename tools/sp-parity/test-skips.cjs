const fs=require('node:fs'),path=require('node:path'),os=require('node:os'),assert=require('node:assert/strict'),cp=require('node:child_process');
const root=fs.mkdtempSync(path.join(os.tmpdir(),'intro-skip-'));
const write=(f,v)=>fs.writeFileSync(path.join(root,f),typeof v==='string'?v:JSON.stringify(v));
const fixture=[
 'SPEED_LOAD taspir2 100 1','SPEED_SKILL 0',
 'DEBUG: player(0): set( "SET_CINEMATIC_SKIPSCRIPT", "taspir2/intro_skip" ); [100]',
 'DEBUG: player(0): QA_SITE 93; [100]','DEBUG: player(0): camera( ENABLE ); [100]',
 'SPEED_SKIP taspir2 10100 103 10000',
 'DEBUG: player(0): QA_SITE 103; [10200]','DEBUG: player(0): camera( ENABLE ); [10200]',
 'CAMPCLOCK map=10200',
 'DEBUG: player(0): camera( DISABLE ); [10300]',
 'SPEED_FRAME taspir2 14000 0 0 1 1 2 3 90 100 1'].join('\n');
function run(name){
 return cp.spawnSync(process.execPath,[path.join(__dirname,'compare-skips.cjs'),path.join(root,name+'.csv'),root],{encoding:'utf8',windowsHide:true});
}
try{
 write('trigger-plan.json',{sites:[{map:'taspir2',key:'taspir2/intro#1',no:93},{map:'taspir2',key:'taspir2/intro_skip#2',no:103}]});
 for(const side of ['sp','nic']){
  fs.mkdirSync(path.join(root,side));
  write(side+'/inputs-0.txt','taspir2\n103 10 10000 0 0 0 0 0');
  write(side+'/attempts.jsonl',{idx:0,map:'taspir2',side,skill:0,requestedSkill:0,profile:true,fixed:'50',scale:'1',speed:5,starts:2,stops:1,ready:1,loaded:1,begun:true,cam:false,hp:100,last:14000,skipAt:10100,skipMode:'early',status:'skip-return'});
  write(side+'/step-0.log',fixture);
 }
 const result=run('good');assert.equal(result.status,0,result.stderr);
 for(const [i,s] of [fixture.replace('103;','104;'),fixture.replace('intro_skip','intro_skip2'),fixture.replace('SPEED_SKIP','MISSING'),fixture.replace('DISABLE','MISSING'),fixture+'\nSPEED_SKIP taspir2 10600 103 10500'].entries()){
  write('nic/step-0.log',s);assert.equal(run('bad'+i).status,1);
 }
 const sites=[['kyle_cr_setup#0',68],['kyle_control_room#2',69],['kyle_control_room_skip#1',70]].map(([key,no])=>({map:'vjun1',key:'vjun1/'+key,no}));
 write('trigger-plan.json',{sites});
 const room=['SPEED_LOAD vjun1 50 1','SPEED_SKILL 0','SPEED_LAND vjun1 80 0 1007 1 1 2 3',
  'DEBUG: kyle(1): QA_SITE 68; [100]','DEBUG: kyle(1): camera( ENABLE ); [100]','CAMPCLOCK map=100',
  'DEBUG: kyle(1): QA_SITE 69; [150]','DEBUG: kyle(1): camera( ENABLE ); [150]','CAMPCLOCK map=150',
  'DEBUG: kyle(1): set( "SET_CINEMATIC_SKIPSCRIPT", "vjun1/kyle_control_room_skip" ); [150]',
  'SPEED_SKIP vjun1 3100 70 3000',
  'DEBUG: kyle(1): QA_SITE 70; [3250]','DEBUG: kyle(1): camera( ENABLE ); [3250]','CAMPCLOCK map=3250',
  'DEBUG: kyle(1): camera( DISABLE ); [3400]','SPEED_FRAME vjun1 4200 0 0 1 1 2 3 90 100 1'].join('\n');
 for(const side of ['sp','nic']){
  write(side+'/inputs-0.txt','vjun1\n1007 15 1 2 3 4 5 6');
  write(side+'/attempts.jsonl',{idx:0,map:'vjun1',side,skill:0,requestedSkill:0,profile:true,fixed:'50',scale:'1',speed:5,starts:3,stops:1,ready:1,loaded:1,begun:true,cam:false,hp:100,last:4200,skipAt:3100,skipMode:'control',status:'skip-return'});
  write(side+'/step-0.log',room);
 }
 const control=run('control');assert.equal(control.status,0,control.stderr);
 for(const [i,s] of [room.replace('SPEED_LAND','MISSING'),room.replace('1007','1008'),room.replace('69;','68;'),room.replace('70 3000','70 2500')].entries()){
  write('nic/step-0.log',s);assert.equal(run('wrongroom'+i).status,1);
 }
 console.log('Intro and control room skip transitions verified. Wrong sites, stale bindings, missing or duplicate inputs and missing disable rejected.');
}finally{
 for(const f of ['trigger-plan.json','good.csv','control.csv',...['sp','nic'].flatMap(s=>['step-0.log','inputs-0.txt','attempts.jsonl'].map(n=>s+'/'+n))]){
  if(fs.existsSync(path.join(root,f)))fs.unlinkSync(path.join(root,f));
 }
 for(const s of ['sp','nic'])fs.rmdirSync(path.join(root,s));fs.rmdirSync(root);
}
