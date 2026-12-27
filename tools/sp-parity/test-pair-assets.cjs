'use strict';
const assert=require('node:assert/strict');
const {compareProfiles}=require('./pair-campaign.cjs');
const sp={model:'nicsithsidious_vanilla/default',sex:'male',saber:'saber_sidious_hd',second:'none',playerSha256:'a'.repeat(64),hiltSha256:'1'.repeat(64),animations:'stock'};
const nic={...sp,animations:'configured',configSha256:'0'.repeat(64),humanoidSha256:'f'.repeat(64)};
assert.equal(compareProfiles(sp,nic),'stock SP / configured NicJK');
assert.equal(compareProfiles(sp,sp),'stock SP / stock NicJK');
assert.match(compareProfiles(null,sp),/legacy/);
for(const [k,v] of Object.entries({...nic,sex:'female',second:'another',playerSha256:'2'.repeat(64),hiltSha256:'3'.repeat(64),animations:'unknown',configSha256:'',humanoidSha256:''})){
 if(nic[k]===v)continue;
 assert.throws(()=>compareProfiles(sp,{...nic,[k]:v}));
}
assert.throws(()=>compareProfiles(nic,nic));
console.log('Player, hilt, reference and configured profile checks passed.');
