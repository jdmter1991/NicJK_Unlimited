// Join a launch to its first collision. A reused entity slot starts a new shot.
const fs=require('fs'),p=require('path'),assert=require('node:assert/strict')
const {trace}=require('./escort-report.cjs'),{csv}=require('./speed-report.cjs')
function impacts(log,start){
 const pending=new Map(),shots=[],wounds=[]
 for(const l of log.split(/\r?\n/)){
  if(!/^SPEED_(?:AIM|IMPACT|WOUND) /.test(l))continue
  const [event,time,id,...a]=l.split(' ')
  assert(Number.isFinite(+time)&&Number.isFinite(+id))
  if(+time<start)continue
  if(event==='SPEED_WOUND'){
   assert.equal(a.length,5)
   wounds.push([time-start,+id,+a[0],id-a[0],...a.slice(1)])
  }else if(event==='SPEED_AIM'){
   assert.equal(a.length,11)
   const [owner,target,x,y,z,vx,vy,vz,tx,ty,tz]=a.map(Number)
   assert(a.every(v=>Number.isFinite(+v)))
   const horizontal=vx*vx+vy*vy
   const dt=horizontal?((tx-x)*vx+(ty-y)*vy)/horizontal:0
   const miss=Math.hypot(x+dt*vx-tx,y+dt*vy-ty)
   const q={t:time-start,id,owner,target,x,y,z,vx,vy,vz,tx,ty,tz,side:miss.toFixed(1),height:(z+dt*vz-tz).toFixed(1),result:'unobserved',at:'',entity:'',kind:'',hx:'',hy:'',hz:''}
   pending.set(id,q);shots.push(q)
  }else{
   assert.equal(a.length,5)
   const q=pending.get(id)
   if(!q)continue
   pending.delete(id)
   const [entity,kind,hx,hy,hz]=a
   Object.assign(q,{result:+entity===q.target?'target':kind,at:time-start,entity,kind,hx,hy,hz})
  }
 }
 return {shots,wounds}
}
module.exports={impacts}
if(require.main===module){
 const [to,...runs]=process.argv.slice(2)
 fs.mkdirSync(to,{recursive:true})
 const launches=[['Run','Engine','Launch ms','Missile','Shooter','Target','X','Y','Z','VX','VY','VZ','Target X','Target Y','Target Z','Horizontal offset','Height offset','First contact','Impact ms','Entity','Class','Hit X','Hit Y','Hit Z','Prisoner']]
 const damage=[['Run','Engine','Time ms','HP','Damage','Remaining','Method','Attacker','Type','Inflictor']]
 for(const dir of runs)for(const side of ['sp','nic']){
  const f=p.join(dir,side,'attempts.jsonl');if(!fs.existsSync(f))continue
  const a=fs.readFileSync(f,'utf8').trim().split('\n').map(JSON.parse).find(x=>x.map==='t2_rancor')
  if(!a)continue
  assert(a.profile&&a.skill===a.requestedSkill&&a.escort)
  const log=fs.readFileSync(p.join(dir,side,'step-'+a.idx+'.log'),'utf8'),q=trace(log)
  const {shots,wounds}=impacts(log,q.start)
  const counts={}
  for(const s of shots){
   const n=q.names.get(s.target)
   launches.push([p.basename(dir),side,...Object.values(s),n||''])
   if(n)counts[s.result]=(counts[s.result]||0)+1
  }
  for(const w of wounds)damage.push([p.basename(dir),side,...w])
  console.log(p.basename(dir),side,shots.length,counts,wounds.slice(-2))
 }
 fs.writeFileSync(p.join(to,'impacts.csv'),csv(launches))
 fs.writeFileSync(p.join(to,'wounds.csv'),csv(damage))
}
