// Run from the runner folder with Node.js 20+. No game or map data required.
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict'),cp=require('node:child_process');
const root=fs.mkdtempSync(path.join(process.cwd(),'test-camera-'));
function write(file,data){fs.writeFileSync(path.join(root,file),data)}
function read(file){return fs.readFileSync(path.join(root,'report',file+'.csv'),'utf8')}
function run(tool){const r=cp.spawnSync(process.execPath,[path.join(__dirname,tool+'.cjs'),root],{encoding:'utf8'});assert.equal(r.status,0,r.stderr)}
const scenes=['setup','next','skip'].map((name,i)=>({script:'test/'+name,mode:i===2?'alternate':i?'target':'entry',skip:i?undefined:'test/skip',count:1,sites:[1],moves:[],bindings:[{owner:name,file:'test/'+name}]}));
write('route-plan.json',JSON.stringify({maps:[{map:'test',scenes}],support:[],shared:[]}));
for(const engine of ['sp','nic'])fs.mkdirSync(path.join(root,engine));
const header='Cvar mapname = "test"\nCvar timescale = "1"\nCvar sex = "male"\nCvar model = "nicsithsidious_vanilla/default"\nQA_READY_0\n';
function test(lines,status='disabled'){
 for(const engine of ['sp','nic']){
  write(engine+'/attempts.jsonl',JSON.stringify({idx:0,map:'test',method:'entry',script:'test/setup',side:engine,speed:1,ready:true,status,cam:2})+'\n');
  write(engine+'/step-0.log',header+'DEBUG: setup(1): camera( ENABLE ); [20100]\n'+lines.join('\n')+'\n');
 }
 run('route-compare');run('route-poses');
}
try{
 const next='DEBUG: next(2): camera( ENABLE ); [20150]',end='DEBUG: next(2): camera( DISABLE ); [21150]';
 test([next,end]);
 assert.match(read('routes'),/overlapping cameras/);
 test(['DEBUG: setup(1): use( "next" ); [20150]',next,end]);
 assert.match(read('routes'),/commands equal at 1x/);
 assert.match(read('camera-transitions'),/"handoff"/);
 test(['DEBUG: setup(1): set( "SET_CINEMATIC_SKIPSCRIPT", "test/skip" ); [20100]','QA_SKIP_0',next,'DEBUG: next(2): camera( DISABLE ); [20150]'],'skipped');
 assert.match(read('routes'),/"partial or skipped","no"/);
 assert.match(read('camera-transitions'),/"skip","test\/skip"/);
 const route=['DEBUG: setup(1): camera( PATH, "test/shot"); [20110]','DEBUG: actor(3): set( "SET_ANGLES", "0 270 0" ); [20150]','CAMPFRAME 560 3 STAND 1 STAND 1 yaw=-90.0',...Array.from({length:3},(_,i)=>'CAMPLENS '+(500+200*i)+' fov=70.00 origin=1.00,2.00,3.00 pitch=0 yaw=0')];
 test([...route,end]);
 assert.match(read('camera-paths'),/stationary, inspect/);
 assert.match(read('heading-review'),/"270","-90","0.00"/);
 test([...route,'CAMPLENS 1100 fov=70.00 origin=1.00,8.00,3.00 pitch=0 yaw=0',end]);
 assert.match(read('camera-paths'),/"6.00","movement observed"/);
 test([...route,'ROFF camera playback failed: test/shot.rof not found',end]);
 assert.match(read('camera-paths'),/load error/);
 const tags=[[44,4040,-428],[130,3612,1003]];
 const shots=tags.map((pos,i)=>'DEBUG: anon(3): camera( MOVE, <'+pos.join(' ')+'>, 0 ); ['+(20110+10*i)+']');
 const setPlan=()=>write('route-plan.json',JSON.stringify({maps:[{map:'test',scenes}],support:[],shared:[]}));
 scenes[1].tagMoves=tags;setPlan();
 test([...shots,end]);assert.match(read('camera-sites'),/ordered camera tags/);
 test([shots[1],shots[0],end]);assert.doesNotMatch(read('camera-sites'),/ordered camera tags/);
 test([shots[0],shots[0],end]);assert.doesNotMatch(read('camera-sites'),/ordered camera tags/);
 scenes[2].tagMoves=tags;setPlan();
 test([...shots,end]);assert.doesNotMatch(read('camera-sites'),/ordered camera tags/);
 const hilt='saber_sidious_hd',glm='models/weapons2/'+hilt+'/saber_w.glm';
 const primary='CAMPHILT 5500 actor=6 primary='+hilt+' model='+glm+' secondary=none attached=1';
 const script='DEBUG: test_double(6): set( "SET_WEAPON", "WP_SABER" ); [19900]';
 write('route-plan.json',JSON.stringify({maps:[{map:'test',scenes,playerDoubles:['test_double']}],support:[],shared:[]}));
 test(['Cvar saber1 = "'+hilt+'"','Cvar saber2 = "none"',script,primary,
  'CAMPHILT 5500 actor=12 primary=Kyle model=other.glm secondary=none attached=1',
  'DEBUG: belt(9): set( "SET_DISABLE_SHADER_ANIM", "true" ); [20105]',
  'CAMPSHADER 5550 entity=9 model=41 disabled=1 offset=5.550',
  'DEBUG: belt(9): set( "SET_DISABLE_SHADER_ANIM", "false" ); [21305]',
  'CAMPSHADER 6750 entity=9 model=41 disabled=0 offset=0.000',end]);
 run('route-actors');run('route-hilts');
 assert.equal((read('shader-review').match(/"observed"/g)||[]).length,2);
 assert.match(read('hilts'),/"test_double","6","saber_sidious_hd"/);
 assert.doesNotMatch(read('hilts'),/other\.glm/);
 const bad=fs.readFileSync(path.join(root,'nic/step-0.log'),'utf8').replace(primary,primary.replace(glm,'other.glm')).replace('5.550','0.000');
 write('nic/step-0.log',bad);
 run('route-actors');assert.match(read('shader-review'),/inspect shader time/);
 assert.throws(()=>run('route-hilts'));assert.match(read('hilts'),/inspect hilt/);
 console.log('Passed camera, path, tag, shader timing and hilt checks.');
}finally{
 // Only clean the fresh sandbox created above.
 if(path.dirname(root)===process.cwd()&&path.basename(root).startsWith('test-camera-'))fs.rmSync(root,{recursive:true});
}
