const fs=require('node:fs'),path=require('node:path'),os=require('node:os'),assert=require('node:assert/strict')
const {spawnSync}=require('node:child_process'),{trace}=require('./escort-report.cjs')
const sample=(t,c)=>Array.from({length:4},(_,i)=>'SPEED_TRACK '+t+' '+c+' '+(i+1)+' elder jail1_cell'+(i+1)+'_prisoner1 100 0 1 -1 4 65 0 10 5 0 0 2').join('\n')
const log=['SPEED_BEGIN_0','SPEED_READY_0','SPEED_LOAD t2_rancor 100 0','SPEED_SKILL 0',
 'DEBUG: escape_script1(190): QA_SITE 48; [500]',
 'DEBUG: escape_script1(190): camera( ENABLE ); [500]',
 'SPEED_FRAME t2_rancor 500 1 0 0 0 10 5 0 100 3',sample(500,1),
 'DEBUG: npc_rancor1(200): camera( DISABLE ); [4050]',
 'SPEED_FRAME t2_rancor 4100 0 0 0 0 10 5 0 100 3',sample(4100,0),
 'SPEED_BOLT 4200 8 guard 1 0 1150 6 4',
 'SPEED_HIT 4600 1 100 6 6 4 1 8 5 guard blaster_proj',
 'SPEED_FRAME t2_rancor 39400 0 0 0 0 10 5 0 100 3',''].join('\n')
const q=trace(log)
const {dispatch}=require('./escort-report.cjs')
assert.deepEqual(dispatch('SPEED_DISPATCH 4700 198 t1111118380 356 human_merc npc_amb_conv1 204 125\r\n',q.start),[[600,'198','t1111118380','356','human_merc','npc_amb_conv1','204','125']])
assert.throws(()=>dispatch('SPEED_DISPATCH 110 0 truncated',q.start))
assert.deepEqual(dispatch(log,q.start),[])
assert.deepEqual([q.start,q.span,q.shots[0].take,q.bolts[0].velocity,q.deaths.length],[4100,35300,6,1150,0])
assert.throws(()=>trace(log.replace('QA_SITE 48','QA_SITE 47')))
assert.throws(()=>trace(log.replace('camera( DISABLE )','')))
assert.throws(()=>trace(log.replaceAll('jail1_cell1','jail2_cell1')))
const root=fs.mkdtempSync(path.join(os.tmpdir(),'escort-check-'))
try{
 for(const side of ['nic','sp']){
  const out=path.join(root,side),game=path.join(out,'base')
  fs.mkdirSync(game,{recursive:true})
  fs.writeFileSync(path.join(root,'route-plan.json'),'{"maps":[{"map":"t2_rancor"}]}')
  fs.writeFileSync(path.join(root,'trigger-plan.json'),'{}')
  fs.writeFileSync(path.join(root,'inputs.json'),'{"t2_rancor":[]}')
  const run=(skill,mode)=>spawnSync(process.execPath,[path.join(__dirname,'speed-drive.cjs'),root,side,game,'6','speedrun','t2_rancor',mode],{encoding:'utf8',timeout:8000,windowsHide:true,env:{...process.env,NICJK_QA_INPUT:root,NICJK_QA_ESCORT:'1',NICJK_QA_SKILL:String(skill)}})
  const dll=path.join(game,side==='sp'?'jagamex86_64.dll':'jampgamex86_64.dll')
  fs.writeFileSync(dll,'other/inputs.txt\0')
  assert.match(run(1,'prepare').stderr,/Probe input path mismatch/)
  assert(!fs.existsSync(path.join(game,'route.cfg')))
  fs.writeFileSync(dll,path.resolve(root,'inputs.txt').replaceAll('\\','/')+'\0')
  for(const s of [2,1,0]){
   const prep=run(s,'prepare');assert.equal(prep.status,0,prep.stderr)
   const cfg=fs.readFileSync(path.join(game,'route.cfg'),'utf8'),line='set '+(side==='sp'?'g_spskill':'g_npcspskill')+' '+s
   assert(cfg.includes(line)&&cfg.indexOf(line)<cfg.indexOf('devmap t2_rancor'))
  }
  fs.writeFileSync(path.join(game,'qconsole.log'),log)
  const play=run(0,String(process.pid))
  assert.equal(play.status,2,play.stderr)
  const a=JSON.parse(fs.readFileSync(path.join(out,'attempts.jsonl'),'utf8'))
  assert.deepEqual([a.skill,a.requestedSkill,a.escort,a.status],[0,0,true,'route-end'])
  assert.notEqual(run(1,'prepare').status,0)
  fs.unlinkSync(path.join(out,'attempts.jsonl'))
  assert.equal(run(0,'prepare').status,0)
  fs.writeFileSync(path.join(game,'qconsole.log'),log.replace('39400 0 0 0 0 10 5 0 100 3','39400 0 0 0 0 10 5 0 -39 0'))
  assert.equal(run(0,String(process.pid)).status,2)
  assert.equal(JSON.parse(fs.readFileSync(path.join(out,'attempts.jsonl'),'utf8')).status,'death')
 }
 console.log('Both skill cvars, resume protection, camera handback, escort clock and hits passed.')
}finally{fs.rmSync(root,{recursive:true,force:true})}
