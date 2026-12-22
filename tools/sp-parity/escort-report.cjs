// Compare the escort after the actual script camera, using the local gameplay clock.
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict')
const {csv}=require('./speed-report.cjs')
const prisoner=/^jail1_cell([1-4])_prisoner1$/i
function dispatch(log,start){
 const result=[]
 for(const line of log.split(/\r?\n/)){
  if(!line.startsWith('SPEED_DISPATCH '))continue
  const m=line.match(/^SPEED_DISPATCH (\d+) (\d+) (\S+) (\d+) (\S+) (\S+) (-?\d+) (-?\d+)$/)
  assert(m,'Invalid dispatch record')
  result.push([Number(m[1])-start,...m.slice(2)])
 }
 return result
}
function trace(log){
 let armed=false,start=null,last=0,opened=false,closed=false;
 const data=[],hits=[],cue=[],deaths=[],bolts=[]
 for(const l of log.split(/\r?\n/)){
  if(/^DEBUG: .*: QA_SITE 48; /.test(l)){assert(!armed,'Repeated escape');armed=true;continue}
  if(!armed)continue
  if(/^DEBUG: .*: camera\( ENABLE \)/.test(l))opened=true
  if(/^DEBUG: .*: camera\( DISABLE \)/.test(l)&&opened)closed=true
  const p=l.split(' '),type=p.shift()
  if(type==='SPEED_FRAME'){
   last=+p[1]
   if(closed&&start===null&&p[2]==='0')start=last
  }else if(type==='SPEED_TRACK'){
   const [time,camera,id,kind,name,hp,weapon,team,enemy,state,goal,x,y,z,flags,script,anim]=p
   if(!Number.isFinite(+anim))throw Error(l)
   data.push({time:+time,camera:+camera,id:+id,kind,name,hp:+hp,weapon:+weapon,team:+team,enemy:+enemy,state:+state,goal:+goal,x:+x,y:+y,z:+z,flags,script,anim})
  }else if(type==='SPEED_BOLT'){
   const [time,id,kind,enemy,alt,velocity,damage,aim]=p
   bolts.push({time:+time,id:+id,kind,enemy:+enemy,alt:+alt,velocity:+velocity,damage:+damage,aim:+aim})
  }else if(type==='SPEED_HIT'){
   const [time,id,hp,take,damage,mod,flags,attacker,weapon,kind,missile]=p
   hits.push({time:+time,id:+id,hp:+hp,take:+take,damage:+damage,mod:+mod,flags,attacker:+attacker,weapon:+weapon,kind,missile})
  }else if(type==='DEBUG:'&&start!==null){
   const m=l.match(/^DEBUG: (.*?)\(\d+\): (.*); \[(\d+)\]$/)
   if(!m)continue
   if(prisoner.test(m[1])&&/use\( "deathcounter" \)/.test(m[2]))deaths.push([last-start,m[1]])
   if(/deathcounter|MISSIONFAILED|SET_NAVGOAL|SET_NOTARGET|SET_INVISIBLE|SET_BEHAVIOR_STATE|SET_ENEMY|SET_PLAYER_TEAM|SET_ENEMY_TEAM|SET_IMMORTAL|SET_INVINCIBLE|SET_UNDYING|SET_DONTFIRE|SET_IGNORE_ENEMIES/i.test(m[2]))cue.push([last-start,+m[3],m[1],m[2]])
  }
 }
 assert(start!==null&&start>0,'Missing camera handback')
 const names=new Map(data.filter(r=>prisoner.test(r.name)&&r.time<=start).map(r=>[r.id,r.name]))
 assert.equal(names.size,4,'Expected four unique prisoners before camera handback')
 const group=data.filter(r=>names.get(r.id)===r.name&&r.time>=start)
 assert(group.length>0)
 const hall=/^npc_(?:hallweequay[01]|amb_conv[12])$/i
 const watched=data.filter(r=>r.time>=start&&(prisoner.test(r.name)||hall.test(r.name)||names.has(r.enemy)||r.enemy===0||hits.some(h=>h.attacker===r.id)))
 const shots=hits.filter(h=>names.has(h.id)&&h.time>=start)
 return {start,span:last-start,group,names,watched,shots,cue,deaths,bolts:bolts.filter(b=>b.time>=start)}
}
function main(to,runs){
 fs.mkdirSync(to,{recursive:true})
 const tracks=[['Run','Engine','Relative ms','Entity','Type','Name','Health','Weapon','Team','Enemy','Behavior','Goal','X','Y','Z','Flags','Script flags','Leg animation']]
 const damage=[['Run','Engine','Relative ms','Prisoner','HP before','Applied','Raw','Method','Damage flags','Attacker','Weapon','Type','Projectile']]
 const commands=[['Run','Engine','Last sample ms','Script clock ms','Actor','Command']]
 const rifle=[['Run','Engine','Relative ms','Shooter','Type','Enemy','Alternate','Velocity','Raw damage','Aim','Target name']]
 const outcomes=[['Run','Engine','Profile verified','Stop','Reason','Return ms','Observed ms','Damage events','Deaths','Attackers','First hit ms','First death by ms']]
 const hallway=[['Run','Engine','Skill','Saved g_npcSmart','First merc Y over 2612 ms','First hallWeequay1 ms','Bowcaster hits','Bowcaster applied','Observed ms','Deaths by 20s','Deaths by end']]
 const dispatches=[['Run','Engine','Relative ms','Trigger entity','Target','Activator entity','NPC type','Actor name','Enemy','Health']]
 const gates=[['Run','Engine','Recorded dispatches','Hallway calls after camera','First call ms','First activator','Actor name','Enemy']]
 const summaries=[]
 for(const dir of runs)for(const side of ['sp','nic']){
  const name=path.basename(dir),base=path.join(dir,side),idx=path.join(base,'attempts.jsonl')
  if(!fs.existsSync(idx))continue
  const a=fs.readFileSync(idx,'utf8').trim().split('\n').map(JSON.parse).find(a=>a.map==='t2_rancor')
  if(!a)continue
  assert(a.profile&&a.starts===a.stops&&a.goals===a.total&&a.fixed==='50'&&a.scale==='1','Invalid replay '+name+' '+side)
  const log=fs.readFileSync(path.join(base,'step-'+a.idx+'.log'),'utf8'),q=trace(log)
  const calls=dispatch(log,q.start)
  for(const row of calls)dispatches.push([name,side,...row])
  const gate=calls.filter(v=>v[0]>=0&&v[2]==='t1111118380')
  const first=gate[0]||[]
  gates.push([name,side,calls.length,calls.length?gate.length:'unknown',first[0],first[3],first[5],first[6]])
  if(a.requestedSkill!==undefined){
   assert.equal(a.skill,a.requestedSkill,'Unverified difficulty')
   assert.deepEqual([...log.matchAll(/^SPEED_SKILL (-?\d+)\r?$/gm)].map(m=>+m[1]),[a.skill],'Skill readback changed')
  }
  const cfg=path.join(base,'nicjk','nicjk.cfg')
  const smart=side==='nic'&&fs.existsSync(cfg)?fs.readFileSync(cfg,'utf8').match(/^seta g_npcSmart "(\d+)"/mi)?.[1]:''
  const merc=q.watched.find(r=>/^npc_amb_conv[12]$/i.test(r.name)&&r.y>=2612)
  const extra=q.watched.find(r=>/^npc_hallweequay1$/i.test(r.name))
  const bow=q.shots.filter(r=>/^bowcaster/i.test(r.missile))
  hallway.push([name,side,a.skill,smart,merc?merc.time-q.start:'',extra?extra.time-q.start:'',bow.length,bow.reduce((n,h)=>n+h.take,0),q.span,q.span>=20000?q.deaths.filter(d=>d[0]<=20000).length:'',q.deaths.length])
  for(const {time,...b} of q.bolts)rifle.push([name,side,time-q.start,...Object.values(b),q.names.get(b.enemy)||''])
  for(const {time,camera,...v} of q.watched)tracks.push([name,side,time-q.start,...Object.values(v)])
  for(const {time,id,...v} of q.shots)damage.push([name,side,time-q.start,q.names.get(id),...Object.values(v)])
  for(const c of q.cue)commands.push([name,side,...c])
  const counts={}
  for(const h of q.shots){const k=h.kind+' '+h.missile+' '+h.take;counts[k]=(counts[k]||0)+1}
  const bad=[...new Set(q.shots.map(h=>h.kind))].join(', ')
  outcomes.push([name,side,a.profile,a.status,a.failure||'',q.start,q.span,q.shots.length,q.deaths.length,bad,q.shots.length?q.shots[0].time-q.start:'',q.deaths[0]?.[0]])
  const summary={name,side,stop:a.status,skill:a.skill,span:q.span,hits:q.shots.length,deaths:q.deaths.length,bolts:q.bolts.length,counts}
  console.log(JSON.stringify(summary));summaries.push(summary)
 }
 assert(summaries.length>0)
 for(const [f,v] of Object.entries({tracks,damage,commands,outcomes,rifle,hallway,dispatches,gates}))fs.writeFileSync(path.join(to,f+'.csv'),csv(v))
 fs.writeFileSync(path.join(to,'escort.json'),JSON.stringify(summaries,null,2))
}
if(require.main===module)main(process.argv[2],process.argv.slice(3))
module.exports={trace,dispatch,main}
