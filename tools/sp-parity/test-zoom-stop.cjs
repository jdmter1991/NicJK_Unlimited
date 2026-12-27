const assert=require('node:assert/strict');
const {parse,at,viewAt}=require('./camera-compare.cjs');
const cmd=(angle,duration)=>'DEBUG: owner(8): camera( ZOOM, '+angle+', '+duration+'); [276700]';
const frame=(t,f)=>'CAMPLENS '+t+' fov='+f+' origin=1,2,3 pitch=4 yaw=5 roll=6 zt=276643 mt=276643 pt=250993';
const src=['SPCLOCK map=191393 server=191450',cmd(80,0),cmd(60,1050),frame(276694,'79.03'),frame(277645,'60.91'),frame(277744,'60.00')].join('\n');
const a=parse(src);
assert.equal(a.zoomStops.length,1);
assert.equal(a.zoomStops[0].end,277693);
assert(Math.abs(at(a.samples,277700)[0]-60.404)<.001);
assert.equal(viewAt(a,277700)[0],60);
assert.equal(viewAt(a,277693)[0],60);
assert.equal(viewAt(a,277669)[0],60.455);
for(const sample of a.samples)assert.deepEqual(viewAt(a,sample[0]),sample.slice(1));
for(const bad of [src.replace('SPCLOCK','CAMPCLOCK'),src.replace(cmd(80,0),''),src.replace('60.91','61.12'),src.replace('60.00','59.92'),src.replace('277744','277940'),src.replace('zt=276643','zt=276633'),src.replace('CAMPLENS 277744',cmd(50,0)+'\nCAMPLENS 277744'),src.replaceAll('zt=','x=')]){
 const b=parse(bad);
 assert.equal(b.zoomStops.length,0);
 assert.deepEqual(viewAt(b,277700),at(b.samples,277700));
}
console.log('Verified zoom stops, raw frames, invalid clocks, interrupted commands and missing samples.');
