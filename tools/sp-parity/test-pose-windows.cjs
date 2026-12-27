// An animation request can be genuine even if it has no rendered frame.
'use strict';
const fs=require('node:fs'),path=require('node:path'),os=require('node:os');
const {execFileSync}=require('node:child_process'),assert=require('node:assert/strict');
const root=fs.mkdtempSync(path.join(os.tmpdir(),'njk-poses-'));
const sub=path.join(root,'nic'),report=path.join(root,'report');
const set=(name,part,anim,t)=>'DEBUG: '+name+'(12): set( "SET_ANIM_'+part+'", "'+anim+'" ); ['+t+']';
try{
 fs.mkdirSync(sub);
 fs.writeFileSync(path.join(sub,'attempts.jsonl'),JSON.stringify({cam:true,map:'stage',idx:0}));
 fs.writeFileSync(path.join(sub,'step-0.log'),[
  'DEBUG: director(7): camera( ENABLE ); [100]',
  set('lead','BOTH','POSE_A',100),
  set('lead','UPPER','POSE_B',100),
  'CAMPFRAME 110 12 POSE_A 1 POSE_B 1',
  set('lead','BOTH','POSE_C',200),
  set('lead','BOTH','POSE_C',200),
  'CAMPFRAME 210 12 POSE_C 1 POSE_C 1',
  'DEBUG: director(7): remove("LEAD"); [250]',
  set('lead','BOTH','POSE_D',250),
  set('lead','BOTH','POSE_E',300),
  'DEBUG: director(7): remove("lead"); [300]',
  set('lead','BOTH','POSE_F',350),
  'DEBUG: director(7): camera( DISABLE ); [350]',
  'DEBUG: director(7): camera( ENABLE ); [300]',
  set('lead','BOTH','POSE_G',300),
  'DEBUG: director(7): camera( DISABLE ); [400]'
 ].join('\n'));
 execFileSync(process.execPath,[path.join(__dirname,'route-poses.cjs'),root],{windowsHide:true});
 const rows=fs.readFileSync(path.join(report,'pose-review.csv'),'utf8').trim().split(/\r?\n/).slice(1)
   .map(l=>l.slice(1,-1).split('","').slice(-2));
 assert.deepEqual(rows,[
  ['UPPER reassigned to POSE_B','observed'],['','observed'],
  ['LOWER reassigned to POSE_C | UPPER reassigned to POSE_C','insufficient samples'],['','observed'],
  ['remove requested','insufficient samples'],['remove requested','insufficient samples'],
  ['camera disabled','insufficient samples'],['','insufficient samples']
 ]);
}finally{
 for(const name of ['report/pose-review.csv','report/heading-review.csv','nic/attempts.jsonl','nic/step-0.log'])
  fs.rmSync(path.join(root,name),{force:true});
 for(const dir of [report,sub,root])if(fs.existsSync(dir))fs.rmdirSync(dir);
}
console.log('PASS animation changes, removal and camera end on the same tick');
