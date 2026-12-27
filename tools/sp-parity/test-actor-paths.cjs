const {parse,wrap,compare,near}=require('./compare-actor-paths.cjs');
const assert=require('node:assert/strict');
const {yaw}=require('./compare-clip-entry.cjs');
assert.equal(Math.abs(yaw([{t:0,yaw:179},{t:100,yaw:-179}],50)),180);
assert.equal(yaw([{t:0,yaw:12},{t:300,yaw:77}],50),undefined);
assert.equal(yaw([{t:10,yaw:2},{t:20,yaw:4}],5),undefined);
assert.equal(wrap(-358),2);
assert.equal(wrap(358),-2);
assert.equal(near([{t:5}],81,75),undefined);
function log(id,t,yaw){
 const cmd=(d,s)=>'DEBUG: actor('+id+'): '+s+'; ['+(t+d)+']';
 const aim='set( "SET_LOOK_TARGET", "other" )';
 const list=[cmd(0,'camera( ENABLE )'),cmd(0,'set( "SET_ANIM_BOTH", "BOTH_CIN_19" )'),cmd(0,aim),
 'DEBUG: other('+(id+1)+'): wait( 50 ); ['+t+']'];
 for(const dt of [0,100,700,810,920]){
  list.push('CAMPPOSE '+(dt+t)+' '+id+' eyes=1,0,1 yaw='+yaw+' pitch=4 hand=1,2,3');
  list.push('CAMPPOSE '+(dt+t)+' '+(id+1)+' eyes=-1,0,1 yaw=0 pitch=4 hand=1,2,3');
 }
 list.push(cmd(1000,aim),cmd(1000,'set( "SET_LOOK_TARGET", "NULL" )'),cmd(1050,'camera( DISABLE )'));
 return list.join('\n');
}
const s=log(3,1700,179),m=log(45,900,-179);
const rows=compare(parse(s),parse(m));
assert.equal(rows.length,5);
assert.equal(rows[2][8],'2.00');
assert.equal(rows[2][11],'1.00');
assert.equal(rows[2][12],'1.00');
assert.equal(rows[2][13],3);
assert.equal(rows[3].at(-1),'superseded');
assert.equal(rows[4].at(-1),'no pair');
assert.throws(()=>compare(parse(s),parse(m.replace('CIN_19','CIN_18'))),/Assignment differs/);
assert.throws(()=>parse(s.replace('camera( DISABLE )','wait( 50 )')),/Incomplete/);
assert.throws(()=>parse(s+'\n'+s),/one camera/);
assert.throws(()=>parse(s.replaceAll('CAMPPOSE','SKIP')),/No recorded/);
console.log('Paired pose checks passed');
