// Static report. No external resources or script-supplied markup.
module.exports=data=>String.raw`<!doctype html><html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>NicJK · Campaign trigger audit</title>
<style>
:root{color-scheme:dark;--a:#9ef0d3;--dim:#a3b2cc;--b:#293750;--bg:#0e1625}
*{box-sizing:border-box}body{margin:0;background:#080f1c;color:#ecf0fa;font:15px/1.5 system-ui,sans-serif}
main{max-width:1320px;margin:auto;padding:36px 4vw}header{border-top:2px solid var(--a);padding-top:22px}
aside,small,p{color:var(--dim)}h1{font-size:clamp(26px,4vw,47px);line-height:1.15;letter-spacing:-.04em;margin:10px 0}
h2{font-size:20px;margin-top:30px}p{margin:8px 0;max-width:90ch}.kicker{color:var(--a);font:bold 12px monospace;letter-spacing:.13em}
section{display:grid;grid-template-columns:repeat(auto-fit,minmax(157px,1fr));gap:10px;margin:26px 0}
article,details{background:var(--bg);border:1px solid var(--b);border-radius:8px;padding:14px}
article b{display:block;font:600 27px system-ui;color:var(--a)}article span{font-size:13px;color:var(--dim)}
nav{display:flex;gap:8px;align-items:center;flex-wrap:wrap;margin:15px 0}button,input,select{background:#121f34;color:inherit;font:inherit;padding:8px 12px;border:1px solid #364966;border-radius:6px;max-width:100%}
button,summary,select{cursor:pointer}button.active,button:hover{background:#a2eed6;color:#10243a}input{flex:1;min-width:175px}
.wrap{overflow:auto}table{width:100%;border-spacing:0;border-collapse:collapse;text-align:left;font-size:14px}td,th{padding:10px;vertical-align:top;border-bottom:1px solid var(--b)}
th{font-size:12px;color:var(--dim);font-weight:500;white-space:nowrap}tr:hover td{background:#142036}code{color:#c3d6ff;overflow-wrap:anywhere}
.bad{color:#ff978b}.ok{color:var(--a)}.dim{color:var(--dim)}.warn{color:#ffce85}.pill{white-space:nowrap;font-weight:600}
td small{display:block;max-width:36ch}td details{background:none;border:none;padding:0;min-width:200px}details p{font-size:14px}summary{color:#b4d2ff}
footer{padding-top:18px;color:var(--dim)}#clear{margin-left:auto}#tally{color:var(--a);font-size:14px}
</style><main><header><div class=kicker>NICJK &nbsp; / &nbsp; OPENJK SP &nbsp; + &nbsp; NICJK</div><h1>Campaign trigger audit</h1>
<p>Each row represents one camera start instruction. Expand the script name to inspect its location, ending and measured differences.</p>
<p><b>${data.totals?.skillPairs??0} of ${data.totals?.sites??0}</b> matched camera sequences at a verified common difficulty. ${data.totals?.skillStrict??0} also met all measured limits at least once. The totals below can include historical runs without an in-game difficulty reading.</p></header>
<section id="cards"></section><p id="history"></p><p id="prior"></p>
<details><summary>How to read this audit</summary>
<p>The player teleports close to reachable map triggers, then tries to walk, use a control or attack a breakable. Auto-starts play during the normal map load. A landing, a nearby camera and a confirmed script start are separate observations. Some scenes require mission progress, a combat result, a branch or a skip.</p>
<p>Both clients must log the same script and instruction. A segment ends on DISABLE, a handoff to another identified start, or a confirmed level exit. A stall stays incomplete. Counts give camera commands, voice cues and animation requests. A match needs the same approach, ending and camera instructions in order. Separate retries stay separate.</p>
<p>Within limits also requires matching voice cues and animation requests per actor, at most 100 ms of camera, voice and duration drift, and paired views at 90% or more of the eligible times. The limits are 1 unit of position and 0.15° of rotation or field of view. Views are interpolated every 50 ms starting at 250 ms. Raw frames within 150 ms of an instant cut are saved separately. The view values are FOV, X, Y, Z, pitch, yaw and roll. These checks do not certify rendered poses, props, lip sync, audio playback, player routing or completion of a mission.</p>
<p>Unknown markers, clock or profile errors and interrupted camera sequences remain open. The evidence archive includes the command list, view samples, approach coordinates and console messages. An approach ID describes when the camera started and may be unrelated to its cause.</p></details>
<h2>Camera starts</h2><nav id="filters"></nav>
<nav><input id="needle" placeholder="Find a script, map or trigger" aria-label="Filter results"><select id="level" aria-label="Map"><option value="">All maps</option></select><span id="tally"></span><button id="clear">Reset</button></nav>
<div class="wrap"><table><thead><tr><th>Site</th><th>Map and script</th><th>SP</th><th>NicJK</th><th>Camera list</th><th>Result</th></tr></thead><tbody id="rows"></tbody></table></div>
<h2>Trigger approaches</h2>
<p>Numbers in the client columns are actual camera starts observed during that approach. A dash means no start was logged. Select a map above to narrow the locations and attempts together.</p>
<nav><button id="miss">Only missing landings</button><span id="landcount" class="dim"></span></nav>
<div class="wrap"><table><thead><tr><th>Map</th><th>Entity</th><th>Action</th><th>Possible scene or prerequisite</th><th>SP</th><th>NicJK</th></tr></thead><tbody id="dest"></tbody></table></div>
<h2>Map attempts</h2><p>Route end means the input list finished. Exit trigger means the map requested an exit. A trigger run cannot certify a gameplay clear.</p>
<div class=wrap><table><thead><tr><th>Map</th><th>Run</th><th>Client</th><th>Landings</th><th>Starts</th><th>Profile</th><th>Difficulty</th><th>Stop</th><th>Seconds</th></tr></thead><tbody id="attempts"></tbody></table></div>
<footer>Local campaign QA · Script and camera telemetry · No external resources</footer></main>
<script type="application/json" id="data">${JSON.stringify(data).replaceAll("<","\\u003c")}</script>
<script>
const $=id=>document.getElementById(id),d=JSON.parse($('data').textContent),t=d.totals;
$('history').textContent=t.complete+' starts reached an ending in both clients on at least one paired attempt. '+t.matchedOnce+' had matching camera lists at least once. '+t.withinOnce+' were within all limits at least once. The cards and filters above the table count only consistent results across recorded occurrences.';
if(d.reports.some(r=>r.fixture))$('prior').textContent='The earlier controlled start test is shown separately under each script. It tests short camera openings and contributes no trigger or full-scene credit.';
function el(tag,into,txt,cls){let n=document.createElement(tag);if(txt!=null)n.textContent=txt;if(cls)n.className=cls;into.append(n);return n}
for(let [n,label] of [[t.pairedMaps+'/'+t.maps,'Maps attempted in both'],[t.pairedLandings+'/'+t.points,'Destinations reached in both'],[t.both+'/'+t.sites,'Same starts in both'],[t.same+'/'+t.sites,'Matching camera lists'],[t.states['Within limits']||0,'Within measured limits'],[t.samples.toLocaleString(),'Paired view samples']]){
 const a=el('article',$('cards'));el('b',a,n);el('span',a,label)
}
const choices={'All':r=>true,'Open':r=>r.state!=='Within limits','Camera matches':r=>r.same,'Review':r=>r.state==='Review','Incomplete':r=>r.state==='Incomplete','One client':r=>r.sp!==r.nic,'Unseen':r=>r.state==='Unseen','Within limits':r=>r.state==='Within limits'};
let mode='All',miss=false;
for(let s of Object.keys(choices))el('button',$('filters'),s).onclick=()=>{mode=s;render()};
for(let m of [...new Set(d.reports.map(r=>r.map))].sort())el('option',$('level'),m).value=m;
function render(){
 for(let n of $('filters').children)n.classList.toggle('active',n.textContent===mode);
 const map=$('level').value,q=$('needle').value.toLowerCase().trim(),here=r=>!map||r.map===map;
 $('rows').replaceChildren();$('attempts').replaceChildren();$('dest').replaceChildren();
 for(const r of d.reports.filter(r=>here(r)&&choices[mode](r)&&[r.map,r.key,r.no,r.links,r.reasons,r.state].join(' ').toLowerCase().includes(q))){
  let tr=el('tr',$('rows'));el('td',tr,r.no,'dim');let cell=el('td',tr),det=el('details',cell);
  el('summary',det,r.key);el('small',cell,r.map+' · '+r.mode+(r.links.length?' · '+r.links.join(', '):''));
  for(const z of r.tries){
   el('p',det,z.run+' / '+z.n);
   for(const [s,name,count,ms] of [[z.sp,'SP',z.a,z.ms],[z.nic,'NicJK',z.b,z.ms2]])if(s)el('small',det,name+' · '+s+' · '+count+' · '+(ms??'—')+' ms');
   if(z.drift!=null)el('small',det,'Peak camera drift '+z.drift+' ms · voice '+(z.voiceDrift??'—')+' ms');
   if(z.samples)el('small',det,z.inRange+' of '+z.samples+' views in range · peak position, pitch, yaw, roll, FOV · '+z.peak.join(' / '));
   el('small',det,z.why||z.state);
   for(const [what,a,b] of z.details||[]){
    el('small',det,what,'warn');el('small',det,'SP · '+a);el('small',det,'NicJK · '+b)
   }
  }
  if(!r.tries.length)el('p',det,'No identified start in this report.');
  if(r.fixture){
   const f=r.fixture;
   el('p',det,'Controlled opening · '+f.status+' · '+f.samples+' paired views · commands '+f.ops);
  }
  for(let k of ['a','b'])el('td',tr,r.tries.map(x=>x[k]||'—').join(' · ')||'—');
  el('td',tr,r.same?'Same':r.matchedOnce?'Mixed':r.both?'Check':'—',r.same?'ok':'dim');
  let status=el('td',tr);el('span',status,r.state,'pill '+(r.state==='Within limits'?'ok':r.state==='Incomplete'?'bad':r.state==='Unseen'||r.state==='Outside run'?'dim':'warn'));
  if(r.reasons.length)el('small',status,r.reasons.join(' · '))
 }
 $('tally').textContent=$('rows').children.length+' sites';
 for(const p of d.locations.filter(v=>here(v)&&(!miss||!v.pair))){
  const tr=el('tr',$('dest'));
  el('td',tr,p.map);el('td',tr,p.id,p.pair?'ok':'warn');el('td',tr,p.kind);el('td',tr,p.role);
  for(const s of ['sp','nic']){
   const td=el('td',tr),visits=p.trials.filter(a=>a.engine===s);
   if(!visits.length)el('small',td,'No attempt');
   for(const a of visits){
    el('small',td,a.run+' · '+a.landing+(a.overlap?' · overlap':'')+(a.button?' · button':''));
    el('span',td,a.sites||'—',a.sites?'ok':'dim')
   }
  }
 }
 $('landcount').textContent=$('dest').children.length+' destinations';
 $('miss').classList.toggle('active',miss);
 for(const a of d.attempts.filter(here)){
  let tr=el('tr',$('attempts'));for(let v of [a.map,a.run,a.s==='nic'?'NicJK':'SP',a.land+'/'+a.planned,a.starts+(a.unknown?' + '+a.unknown+' unknown':''),a.profile?'OK':'Check',a.requestedSkill===undefined?'Historical':(['Easy','Normal','Hard'][a.skill]||'Unknown'),a.status+(a.exit?' → '+a.exit:'')+(a.error?' · '+a.error:''),a.elapsed])el('td',tr,v)
 }
}
$('level').onchange=$('needle').oninput=render;$('miss').onclick=()=>{miss=!miss;render()};$('clear').onclick=()=>{mode='All';miss=false;$('level').value=$('needle').value='';render()};render()
</script></html>`;
