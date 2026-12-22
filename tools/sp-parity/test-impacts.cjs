const {impacts}=require('./impact-report.cjs'),assert=require('node:assert/strict')
const aim='SPEED_AIM 120 33 8 9 10 5 7 0 100 1 11 105 0'
const hit='SPEED_IMPACT 1120 33 9 NPC 10 105 8'
const q=impacts([aim,hit,hit,aim.replace('120','1130'),aim.replace('120','1140'),hit.replace('1120','2140').replace('9 NPC','1022 worldspawn'),'SPEED_WOUND 2340 100 139 5 29 rancor NPC'].join('\r\n'),100)
assert.deepEqual(q.shots.map(s=>s.result),['target','unobserved','worldspawn'])
assert.deepEqual([q.shots[0].side,q.shots[0].height,q.shots[0].at],['1.0','8.0',1020])
assert.equal(q.wounds[0][3],-39)
assert.deepEqual(impacts(aim+'\n'+hit,200).shots,[])
assert.throws(()=>impacts(aim.slice(0,-3),100))
console.log('First contact, slot reuse, missing collisions, damage and time window passed')
