// Check path cut timing independently of the size and direction of a jump.
const assert=require('node:assert/strict');
const {parse,acrossPathCut}=require('./camera-compare.cjs');
const {viewDifferences}=require('./trigger-report.cjs');
const log=[
 'CAMPCLOCK map=1175 server=1175',
 'DEBUG: test(5): camera( ENABLE ); [52075]',
 'DEBUG: test(5): camera( PATH, "sample/shot"); [52175]',
 ...[250,350,450,550,650].map(t=>'CAMPLENS '+(1175+t)+' fov=60 origin='+(t<500?15:865)+',0,0 pitch=0 yaw=0 roll=0')
].join('\n'),key='scripts/sample/shot.rof';
const plain=parse(log),cut=parse(log,{[key]:[400]});
assert.deepEqual(cut.pathJumps,[500]);
assert.deepEqual(acrossPathCut(cut,500),[500,450,550]);
for(const t of [50,250,450,550,650,750])assert.equal(acrossPathCut(cut,t),undefined);
const exact={...cut,samples:cut.samples.concat([[1675,60,865,0,0,0,0,0]]).sort((a,b)=>a[0]-b[0])};
assert.equal(acrossPathCut(exact,500),undefined);
assert.deepEqual(acrossPathCut(exact,475),[500,450,500]);
assert.equal(acrossPathCut(exact,525),undefined);
assert.equal(viewDifferences(exact,exact,700).ticks.length,9);
assert.equal(viewDifferences(plain,plain,700).ticks.length,9);
assert.equal(viewDifferences(plain,exact,700).peak[0],425);
const measured=viewDifferences(cut,exact,700);
assert.equal(measured.ticks.length,8);
assert.equal(measured.eligible,8);
assert.equal(measured.peak[0],0);
assert.deepEqual(measured.brackets,[[500,500,450,550,'','','']]);
assert.equal(measured.edge.length,9);
assert.equal(viewDifferences(cut,cut,700).brackets.length,1);
assert.deepEqual(parse(log,{other:[400]}).pathJumps,[]);
assert.deepEqual(parse(log.replace('shot','SHOT.rof'),{[key]:[400]}).pathJumps,[500]);
for(const x of [null,1,[1.5],[-5],['500']])assert.throws(()=>parse(log,{[key]:x}));
console.log('Verified authored cuts, delayed path start, independent clocks, exact samples and unindexed jumps.');
