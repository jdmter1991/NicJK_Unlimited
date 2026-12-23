// Compare paired use-button captures. A skip is a transition, not
// evidence that the full opening, normal route or gameplay was completed.
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const {extract,closed}=require('./trigger-report.cjs');
const {compare,csv,byActor}=require('./speed-report.cjs');
const [out,...runs]=process.argv.slice(2);
assert(out&&runs.length,'Supply fresh CSV, then paired run directories');
const read=f=>fs.readFileSync(f,'utf8').trim();
const rows=[['Map','Site','Script','Input ms SP','Input ms NicJK','SP dispatch ms','NicJK dispatch ms','SP transition ms','NicJK transition ms','Camera commands','Camera sequence','Voice order','Animation assignments','SP weapon','NicJK weapon','Both returned']];
const seen=new Set();
// OpenJK game/weapons.h and NicJK game/bg_weapons.h assign different IDs.
const wp={
 sp:'NONE SABER BLASTER_PISTOL BLASTER DISRUPTOR BOWCASTER REPEATER DEMP2 FLECHETTE ROCKET_LAUNCHER THERMAL TRIP_MINE DET_PACK CONCUSSION MELEE ATST_MAIN ATST_SIDE STUN_BATON'.split(' '),
 nic:'NONE STUN_BATON MELEE SABER BRYAR_PISTOL BLASTER DISRUPTOR BOWCASTER REPEATER DEMP2 FLECHETTE ROCKET_LAUNCHER THERMAL TRIP_MINE DET_PACK CONCUSSION BRYAR_OLD EMPLACED_GUN'.split(' ')
};
for(const spec of runs){
 const [root,test=root]=spec.split('|');
 const plan=JSON.parse(read(path.join(root,'trigger-plan.json')));
 assert.deepEqual(plan.sites,JSON.parse(read(path.join(test,'trigger-plan.json'))).sites);
 const sides=['sp','nic'].map(side=>{
  const dir=path.join(side==='sp'?root:test,side),text=f=>read(path.join(dir,f));
  return text('attempts.jsonl').split(/\r?\n/).map(JSON.parse).map((a,i)=>{
   assert(a.idx===i&&a.side===side&&a.skipMode&&!a.protectedRun&&a.status==='skip-return'&&a.skipAt&&a.hp>0);
   const instructions=text('inputs-'+i+'.txt').split(/\r?\n/);
   assert.equal(instructions.length,2);assert.equal(instructions[0],a.map);
   const goal=instructions[1].split(' ').map(Number),[target,kind,param]=goal;
   assert(goal.length===8&&goal.every(Number.isSafeInteger));
   const control=a.skipMode==='control',id=control?70:target,delay=control?3000:param;
   if(control){
    assert.equal(a.map,'vjun1');assert.equal(target,1007);assert.equal(kind,15);
   }else{
    assert(a.skipMode==='early'||(a.skipMode==='late'&&a.map==='taspir2'));
    assert.equal(kind,10);
    assert.equal(id,{t1_rail:22,t1_sour:27,t2_dpred:46,taspir2:a.skipMode==='late'?104:103}[a.map]);
    assert.equal(delay,a.skipMode==='late'?61000:10000);
   }
   const site=plan.sites.find(v=>v.no===id&&v.map===a.map);
   assert(site&&(control?site.key==='vjun1/kyle_control_room_skip#1':/\/intro_skip2?#/.test(site.key)),'Unknown skip site');
   const log=text('step-'+i+'.log'),result=extract(plan,[goal],a,log);
   assert.deepEqual(result.issues,[]);
   if(control){
    // Prove the player reached the control room via the gameplay trigger,
    // with both setup scripts live before the input was sent.
    assert.equal(result.probes.length,1);
    const probe=result.probes[0];
    assert.equal(probe.id,target);assert(probe.phase&&probe.time<a.skipAt);
    const room=result.found.filter(c=>c.start<a.skipAt&&c.trigger===target);
    assert.deepEqual(room.map(c=>c.no),[68,69]);
    assert(room[1].start>=probe.time);
   }else assert.equal(result.probes.length,0);
   const uses=log.split('\n').filter(l=>l.startsWith('SPEED_SKIP '));
   assert.equal(uses.length,1);
   const [,map,t,no,actual]=uses[0].split(' ');
   assert(map===a.map&&+no===id&&+t===a.skipAt&&+actual>=delay&&+actual<delay+500);
   const at=log.indexOf(uses[0]),prior=log.slice(0,at),after=log.slice(at);
   const active=[...prior.matchAll(/"SET_CINEMATIC_SKIPSCRIPT", "([^"]+)"/gi)].at(-1)?.[1];
   assert.equal(active?.toLowerCase(),site.key.split('#')[0].toLowerCase());
   assert(after.includes('QA_SITE '+id+';')&&!prior.includes('QA_SITE '+id+';'));
   const clip=result.found.find(c=>c.no===id);
   assert(clip&&closed(clip)&&clip.end==='disable');
   assert(Number.isFinite(clip.view.server)&&clip.view.server>=a.skipAt&&clip.ms!==null);
   assert.equal(result.found.filter(c=>c.no===id).length,1);
   assert(!a.cam&&a.last>a.skipAt&&a.stops>0);
   return {id,map,site:site.key,actual,dispatch:clip.view.server-a.skipAt,clip,weapon:wp[side][a.weapon]??side+' #'+a.weapon,meta:[id,map,goal,a.skill,a.speed,a.skipMode]};
  });
 });
 assert(sides[0].length&&sides[0].length===sides[1].length);
 for(const [i,x] of sides[0].entries()){
  const y=sides[1][i];assert.deepEqual(x.meta,y.meta);assert(!seen.has(x.id));seen.add(x.id);
  const a=x.clip.ev,b=y.clip.ev;
  rows.push([x.map,x.id,x.site,x.actual,y.actual,x.dispatch,y.dispatch,x.clip.ms,y.clip.ms,a.camera.length,compare(a.camera,b.camera).verified,!compare(a.voice,b.voice).first,!byActor(a.anim,b.anim).length,x.weapon,y.weapon,true]);
 }
}
fs.writeFileSync(out,csv(rows),{flag:'wx'});
console.log('Verified paired transitions',seen.size);
