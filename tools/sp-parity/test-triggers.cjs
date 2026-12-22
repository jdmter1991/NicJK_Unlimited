const strict=require('node:assert/strict'),fs=require('node:fs'),path=require('node:path'),vm=require('node:vm');
const {extract,paired,viewDifferences}=require('./trigger-report.cjs');
const {select}=require('./trigger-filter.cjs'),{retry}=require('./trigger-retry.cjs');
const g={test:[[72,0,1,1,1,4,4,4],[12,1,2,2,2,2,2,2]]};
strict.deepEqual(select(g,'test','12,72').test,g.test.slice().reverse());
strict.deepEqual(g.test[0][0],72);
strict.deepEqual(select(g,'test','72,12',true).test.map(q=>q[1]),[5,1]);
strict.deepEqual(select(g,'test','72,12',false,true).test.map(q=>q[1]),[7,1]);
strict.equal(g.test[0][1],0);
for(const ids of ['12,12','99','72;quit','',',72','-1'])strict.throws(()=>select(g,'test',ids));
strict.throws(()=>select(g,'nope','12'));
strict.deepEqual(retry(g,{test:[12]}),{inputs:{test:[g.test[1]]},maps:'test'});
strict.throws(()=>retry(g,{test:[12,12]}));
strict.throws(()=>retry(g,{test:['72']}));
strict.equal(retry(g,{}).maps,'');
const plan={sites:[{no:8,map:'test'},{no:9,map:'test'},{no:10,map:'other'}]};
const a={map:'test',speed:6,fixed:'50',scale:'1',profile:true,status:'route-end',ready:1,loaded:1,begun:true,starts:1};
const say=(cmd,ms=1000)=>'DEBUG: Name(4): '+cmd+'; ['+ms+']';
const camera=[say('QA_SITE 8'),say('camera( ENABLE )'),'CAMPCLOCK map=750'];
for(let i=0;i<1000;i+=50)camera.push('CAMPLENS '+(750+i)+' fov=90.00 origin=1.00,2.00,3.00 pitch=0.00 yaw=-179.99 roll=0.00');
const base=['SPEED_LOAD test 400 2','SPEED_LAND test 500 0 72 1 1 2 3','SPEED_INSIDE test 700 0 72',...camera];
const full=[...base,say('camera( DISABLE )',2000)].join('\n');
function inspect(s,opts={}){return extract(plan,g.test,{...a,...opts},s)}
function one(s,opts={}){let t=inspect(s,opts);return {...t.found[0],error:t.issues.join(', ')}}
const clean=one(full);
strict.equal(clean.trigger,72);
strict.equal(clean.ms,1000);
strict.equal(clean.ev.camera.length,2);
strict.equal(clean.ev.voice.length,0);
strict.equal(paired(clean,clean).state,'Within limits');
strict.equal(paired({...clean,skill:1},{...clean,skill:1}).match,true);
strict.equal(paired({...clean,skill:1},{...clean,skill:0}).match,false);
strict.equal(paired({...clean,skill:1},clean).match,false);
strict.equal(paired({...clean,skillError:true},clean).match,false);
strict(inspect(full,{requestedSkill:1,skill:0}).issues.includes('difficulty'));
strict(inspect(full,{requestedSkill:0}).issues.includes('difficulty'));
strict(!inspect('SPEED_SKILL 0\n'+full,{requestedSkill:0,skill:0}).issues.includes('difficulty'));
strict(inspect('SPEED_SKILL 1\n'+full,{requestedSkill:0,skill:0}).issues.includes('difficulty'));
strict.equal(paired(clean,undefined).state,'SP only');
strict.equal(paired(clean,one(full.replaceAll('-179.99','180.01'))).state,'Within limits');
strict.equal(paired(clean,one(full.replaceAll('1.00,2.00','9.00,2.00'))).state,'Review');
strict.equal(paired(clean,one(full,{profile:false})).match,false);
strict.equal(paired(clean,one(full,{scale:'2'})).match,false);
strict.equal(paired(clean,one(full.replace('camera( DISABLE )','camera( MOVE, 0 ); [1200]\nDEBUG: Name(4): camera( DISABLE )'))).match,false);
strict.equal(paired(clean,one(full.replace('camera( DISABLE )','set( "SET_ANIM_BOTH", "BOTH_WALK1" ); [1300]\nDEBUG: Name(4): camera( DISABLE )'))).state,'Review');
strict.equal(paired(clean,one(full.replace('camera( DISABLE )','sound("CHAN_VOICE", "line.mp3"); [1200]\nDEBUG: Name(4): camera( DISABLE )'))).state,'Review');
strict.equal(paired(clean,one(base.join('\n'),{status:'scene-stalled'})).state,'Incomplete');
for(let token of ['QA_SITE 0','QA_SITE 10','QA_SITE 90','missing']){
 const r=inspect(full.replace('QA_SITE 8',token));strict.equal(r.invalid.length,1);strict.equal(r.found.length,0);
}
strict.equal(inspect(full.replace('QA_SITE 8; [1000]','QA_SITE 8; [999]')).invalid.length,1);
const hand=inspect([...base,say('QA_SITE 9',2000),say('camera( ENABLE )',2000),say('camera( DISABLE )',2400)].join('\n'),{starts:2});
strict.equal(hand.found[0].end,'handoff:9');strict.equal(hand.found[1].ms,400);
strict.equal(inspect(full+'\n'+camera.join('\n'),{starts:2}).found.length,2);
strict.equal(one([...base,'SPEED_EXIT maps/test.bsp 1750 next'].join('\n'),{exit:'next',exitTime:1750,status:'exit-trigger'}).end,'exit:next');
strict.equal(one([...base,'SPEED_EXIT test 1750 next'].join('\n')).end,'unconfirmed-exit');
const menu=one([...base,'SPEED_EXIT test 1750 +ingameGotoTier'].join('\n'),{exit:'+ingameGotoTier',exitTime:1750,status:'exit-trigger'});
strict.equal(paired(menu,menu).match,true);
strict.equal(paired(menu,clean).match,false);
strict.equal(inspect(full+'\nSPEED_LOAD test 0 2').issues.length,1);
strict.equal(inspect(full.replace('SPEED_INSIDE test 700 0 72','SPEED_FRAME test 800 0 0 2 900 2 3 0 100 1')).probes[0].snapped,true);
const cut={...clean.view,cuts:[500]};
const near=viewDifferences(cut,cut,1000);
strict(near.edge.length>0);strict(near.ticks.every(t=>Math.abs(t[0]-500)>150));
const html=require('./trigger-page.cjs')({reports:[{map:'</script><img>'}]});
strict(!html.includes('</script><img>'));new vm.Script(html.split('<script>')[1].split('</script>')[0]);
if(process.argv[2]){
 const dir=process.argv[2],read=k=>JSON.parse(fs.readFileSync(path.join(dir,k+'.json'))),p=read('trigger-plan'),g=read('inputs');
 strict.equal(Object.keys(p.points).length,34);strict.equal(new Set(p.sites.map(s=>s.key)).size,115);
 for(const [map,pts] of Object.entries(p.points)){
  strict.deepEqual(pts.map(p=>p.id),g[map].map(q=>q[0]));
  strict(pts.length<128&&g[map].every(q=>q.length===8&&q.every(Number.isFinite)));
  strict.equal(new Set(pts.map(q=>q.id)).size,pts.length);
 }
 strict.deepEqual(g.t2_wedge.map(q=>q[0]),[417,1300,1302,1296,1299,1303]);
 strict.equal(Object.values(g).flat().length,87);
 strict.deepEqual(g.yavin1b.map(q=>q[0]),[329,21,43,318]);
 strict.deepEqual(g.yavin1b.slice(0,2).map(q=>q[1]),[4,6]);
 strict.equal(g.yavin2.find(q=>q[0]===126)[1],8);
 strict.deepEqual(g.t2_trip.map(q=>q[0]),[629,626,275]);
 strict.equal(g.vjun3.find(q=>q[0]===918)[1],6);
}
console.log('Trigger inventory, input selection, pairing, incomplete clips, clocks, lens cuts and HTML passed.');
