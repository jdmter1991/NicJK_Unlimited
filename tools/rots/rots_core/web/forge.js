'use strict';
const $=id=>document.getElementById(id);
const res=new Map(), pending=new Map();
function forgeLoad(key,value){if(pending.has(key))pending.get(key)(value)}
function asset(key){
 if(!/^[a-z0-9_]+$/i.test(key))throw Error("Invalid resource");
 if(typeof embedded!=="undefined"&&embedded[key])return Promise.resolve(embedded[key]);
 if(!res.has(key)){
  if(res.size>28)res.delete(res.keys().next().value);
  res.set(key,new Promise((resolve,reject)=>{
   const el=document.createElement("script");el.src="ForgeData/"+key+".js";
   pending.set(key,value=>{pending.delete(key);el.remove();resolve(value)});
   el.onerror=()=>{pending.delete(key);res.delete(key);el.remove();reject(Error("Missing "+key+" in ForgeData"))};
   document.head.append(el);
  }));
 }
 return res.get(key);
}
async function unpack(data){
 const bytes=Uint8Array.from(atob(data),c=>c.charCodeAt(0));
 return parts(new Response(new Blob([bytes]).stream().pipeThrough(new DecompressionStream("deflate"))));
}
const set=(key,v)=>$(key).textContent=v, format=t=>(t*1000).toFixed(0)+" ms";
function options(id,values,selected){
 const node=$(id); node.replaceChildren(...values.map(([k,t])=>new Option(t,k)));
 if(selected!==undefined&&values.some(x=>x[0]===selected))node.value=selected;
}
const slotMap=new Map(db.slots.map(x=>[x.name,x])),sourceMap=new Map(db.sources.map(x=>[x.path,x]));
let selected,original,take,epoch=0,ready=false,playing=true,now=0,total=1,span=1,rate=1,angle=.75;
const storage="JA_AnimForge-v1:"+db.digest;
let decisions={};
const identity=()=> $("set").value+"/"+selected.name;
const paneNames=["stock","pick","native"], titles=["A   /   Vanilla JA","B   /   Fitted passage","C   /   Full ROTS"];
const panes=paneNames.map((id,i)=>{
 const el=document.createElement("article");el.id=id;el.className="group";
 el.innerHTML='<div><div class="cap"></div><h2>Loading…</h2></div><canvas></canvas><div class="bar"><span></span></div><div class="reading"><span></span><small></small></div>';
 el.querySelector(".cap").textContent=titles[i];$("stage").append(el);
 return {el,canvas:el.querySelector("canvas"),title:el.querySelector("h2"),bar:el.querySelector(".bar span"),counter:el.querySelector(".reading span"),clock:el.querySelector("small")};
});
const point=(m,i,d)=>[0,4,8].map(r=>m[i*12+r+3]+d*m[i*12+r+2]);
class ForgeView extends View {
 _lines(f){
  const out=this.options.bones?super._lines(f):[];
  if(!f.clip)return out;
  const [k,x]=this._where(f),next=Math.min(k+1,f.clip.header.frames-1);
  function add(a,b,col){out.push(...a,...col,...b,...col)}
  for(const [m,len] of ($("guides").checked?this.blades||[]:[])){
   function pos(d){const a=point(m,k,d),b=point(m,next,d);return a.map((v,j)=>v+x*(b[j]-v))}
   const from=pos(0),to=pos(len);
   if($("trail").checked&&!this.options.travel){
    for(let i=1;i<m.length/12;i++)add(point(m,i-1,len),point(m,i,len),i<=next?[.31,.79,.76]:[.22,.44,.49]);
   }
   for(const w of [-.48,-.24,0,.24,.48]){
    const shift=a=>a.map((v,j)=>v+w*[Math.cos(this.turn),Math.sin(this.turn),0][j]);
    add(shift(from),shift(to),w?[.15,.88,1]:[1,1,1]);
   }
   if(!f.clip.emitter)add(pos(-4),pos(3),[.8,.82,.85]);
  }
  if(!this.options.bones)this.gl.enable(this.gl.DEPTH_TEST);
  return out;
 }
}
function initPanes(){
 for(const p of panes){
  const ctl=document.createElement("section");ctl.className="lane";p.el.append(ctl);
  ctl.innerHTML='<button>Pause</button><input type="range" min="0" max="1" step=".0001" aria-label="Pane position"><select aria-label="Pane speed"><option value="1">1× real</option><option value=".75">0.75×</option><option value=".5">0.5×</option><option value=".25">0.25×</option><option value="1.25">1.25×</option><option value="1.5">1.5×</option></select>';
  p.hold=ctl.querySelector("button");p.slider=ctl.querySelector("input");p.mult=ctl.querySelector("select");
  p.elapsed=0;p.held=false;
  p.hold.onclick=()=>{p.held=!p.held;p.hold.textContent=p.held?"Resume":"Pause";if(!p.held){if(p.elapsed===p.duration)p.elapsed=0;play(true)}};
  p.slider.oninput=()=>{p.held=true;p.hold.textContent="Resume";p.elapsed=p.duration*Number(p.slider.value);render()};
  const v=p.view=new ForgeView(p.canvas,{manual:true});
  for(const ev of ["pointermove","wheel"])p.canvas.addEventListener(ev,()=>{
   if(ev!=="wheel"&&!v.drag)return;
   angle=v.turn;
   for(const other of panes)Object.assign(other.view,{turn:v.turn,lift:v.lift,centre:[...v.centre],far:v.far});
   render();
  },{passive:true});
 }
}
function fit(){
 let radius=69,lo=0,hi=70;
 for(const p of panes){
  if(!p.active)continue;
  const way=$("travel").checked&&p.clip.way;
  if(way)for(let i=0;i<way.length;i+=12){
    radius=Math.max(radius,Math.hypot(way[i+3],way[i+7])+55);
    lo=Math.min(lo,way[i+11]);hi=Math.max(hi,way[i+11]+70);
  }
  for(const [m,d] of p.view.blades)for(let i=0;i<m.length/12;i++){
   const [x,y,z]=point(m,i,d);radius=Math.max(radius,Math.hypot(x,y));
   lo=Math.min(lo,z);hi=Math.max(hi,z);
  }
 }
 const aspect=panes[0].canvas.clientWidth/Math.max(1,panes[0].canvas.clientHeight);
 const far=Math.max(112,((hi-lo)/2+radius*.17)*2.12,radius*2.17/Math.max(.4,aspect));
 for(const p of panes)Object.assign(p.view,{turn:angle,lift:.12,centre:[0,-4,(lo+hi)/2],far});
 render();
}
async function prepare(bodyKey,clipKey,native){
 const [model,clip,standard]=await Promise.all([asset(bodyKey),asset(clipKey).then(unpack),native?null:asset("ja_kyle")]);
 const body=await unpack(model.body),blades=[];
 if(!native){
  const count=clip.header.frames,stride=clip.header.arrays.matrices.shape[1]*12;
  const data=new Float32Array(count*(stride+12));
  for(let i=0;i<count;i++){
   data.set(clip.matrices.subarray(i*stride,(i+1)*stride),i*(stride+12));
   data.set(clip.weapon.subarray(i*12,(i+1)*12),i*(stride+12)+stride);
  }
  clip.matrices=data;clip.header.arrays.matrices.shape[1]++;
  blades.push([clip.emitter,40]);
  const converted=clipKey===original.mapped;
  if(clip.offhand&&(converted||$("style").value==="Dual"||selected.styles.join("")==="Dual"||selected.style==="Dual"))blades.push([clip.offhand,40]);
  if(!converted&&(selected.style==="Staff"||selected.styles.join("")==="Staff"||($("style").value==="Staff"&&selected.styles.includes("Staff"))))blades.push([clip.weapon,-40]);
 }else{
  for(const k of Object.keys(clip))if(/^blade\d+$/.test(k))blades.push([clip[k],40]);
 }
 if(body.header.bones.length!==clip.header.arrays.matrices.shape[1])throw Error("Body and motion disagree");
 return {body,bodyKey,clip,blades,pictures:(standard||model).pictures};
}
function activeTake(){return selected?.picks.find(x=>x.key===$("take").value)}
function flowTime(slot=selected){return (slot.flow||[slot]).reduce((sum,v)=>sum+v.ms,0)/1000}
function fullDuration(){return Math.max(1/60,original.seconds)}
function timing(){
 if(!selected||!original)return;
 const speed=Number($("speed").value);
 if(!Number.isFinite(speed)||speed<.05||speed>4){set("effective","Use 0.05× to 4×. The previous timing is still active.");return;}
 const cut=selected.ms/1000,raw=fullDuration(),mode=$("mode").value;
 rate=(mode==="ja"?raw/cut:mode==="flow"?raw/flowTime():1)*speed;
 span=raw/rate;
 const durations=[$("flow").checked?flowTime():cut,$("middle").value==="fit"?cut:span,span];
 for(const [i,p] of panes.entries()){
  const ratio=p.duration?p.elapsed/p.duration:0;
  p.duration=durations[i];p.elapsed=ratio*p.duration;
 }
 total=Math.max(...panes.filter(p=>p.active).map(p=>p.duration));
 set("effective",rate.toFixed(3)+"× source · "+format(raw)+" → "+format(span)+" · JA cut "+format(cut)+(selected.flow?" · complete "+format(flowTime()):""));
 render();
}
function render(){
 if(!ready||!selected||!original)return;
 for(const [i,p] of panes.entries()){
  if(!p.active||!p.canvas.clientWidth)continue;
  const v=p.view,f=Math.min(1,p.elapsed/p.duration);
  let frame=f,stage="",count=i===2||i===1&&$("middle").value==="full"?original.frames:selected.frames;
  if(i===0&&p.sequence){
    let ms=p.elapsed*1000;
    let j=0;
    while(j<2&&ms>=selected.flow[j].ms){ms-=selected.flow[j].ms;j++}
    const part=selected.flow[j];frame=Math.min(1,ms/part.ms);count=part.frames;
    stage=["Start · ","Cut · ","Return · "][j];
    if(p.clip!==p.sequence[j].clip){
      p.clip=p.sequence[j].clip;v.blades=p.sequence[j].blades;v.setClip(0,p.clip);
    }
  }
  v.time=Math.max(.001,p.clip.header.seconds)*frame;
  v.options.travel=i===2&&$("travel").checked;v.options.bones=$("bones").checked;
  v.draw();p.bar.style.width=f*100+"%";p.slider.value=f;
  p.counter.textContent=stage+(1+Math.round(frame*(count-1)))+" / "+count;
  p.clock.textContent=format(p.elapsed)+" / "+format(p.duration);
 }
 $("scrub").value=Math.min(1,now/total);set("readout",format(now)+" / "+format(total));
}
function play(flag){playing=flag;set("play",flag?"Pause":"Play")}
function rewind(){
 now=0;
 for(const p of panes){p.elapsed=0;p.held=false;p.hold.textContent="Pause"}
 previous=performance.now();render();
}
let previous=performance.now();
function animate(t){
 const elapsed=Math.max(0,(t-previous)/1000);previous=t;
 if(ready&&playing&&!document.hidden){
  const dt=elapsed*Number($("slow").value);
  now+=dt;
  const loop=$("loop").checked;
  now=loop?now%total:Math.min(now,total);
  for(const p of panes){
   if(!p.active||p.held)continue;
   p.elapsed+=dt*Number(p.mult.value);
   p.elapsed=loop?p.elapsed%p.duration:Math.min(p.elapsed,p.duration);
  }
  if(!loop&&panes.every(p=>!p.active||p.held||p.elapsed>=p.duration))play(false);
  render();
 }
 requestAnimationFrame(animate);
}
function updateLayout(){
 if(!original)return;
 const mid=$("middle").value==="fit"?take:original.mapped;
 const hide=$("duo").dataset.duo==="1"||!mid;
 $("pick").querySelector(".cap").textContent=$("middle").value==="fit"?"B   /   Earlier JA fit":"B   /   Full motion on JA";
 $("stage").classList.toggle("duo",hide);
 $("duo").textContent=hide?"Three panes":"A/B only";$("duo").disabled=!mid;
 $("native").querySelector(".cap").textContent=(hide?"B":"C")+"   /   Full ROTS";
}
function decision(){
 if(!selected)return;
 const rec=decisions[identity()];
 set("decision",rec?(rec.kind==="stock"?"Keep JA":rec.kind==="full"?rec.path+" · "+rec.rate.toFixed(3)+"×":"Fitted · "+rec.source)+(rec.note?" · "+rec.note:""):"Undecided");
 set("review","Saved picks · "+Object.keys(decisions).length);
}
function fail(err){set("notice",err.message||String(err));console.error(err)}
async function show(){
 const token=++epoch;ready=false;
 $("choose").disabled=$("fitted").disabled=$("keep").disabled=true;
 if(!selected){set("notice","No matching JA slots.");return}
 take=activeTake();original=sourceMap.get($("source").value);
 $("stage").classList.toggle("empty",!original);
 $("duo").disabled=!original;
 if(!original){
  for(const id of ["meta","trace","why","effective","desc","shared"])set(id,"");
  set("notice",$("everyone").checked?"No matching clip. Change the action or clear filters.":"No matching clip for "+$("set").value+". Try Show all characters or change the filters.");
  decision();return;
 }
 set("notice","Loading motion…");updateLayout();
 const jaBody="ja_"+$("body").value;
 try{
  const middle=$("middle").value==="fit"?take?.key:original.mapped;
  const useFlow=$("flow").checked&&selected.flow;
  const result=await Promise.all([prepare(jaBody,selected.key,false),middle?prepare(jaBody,middle,false):null,prepare(original.model,original.key,true),
    useFlow?prepare(jaBody,selected.flow[0].key,false):null,useFlow?prepare(jaBody,selected.flow[2].key,false):null]);
  if(token!==epoch)return;
  panes[0].sequence=useFlow?[result[3],result[0],result[4]]:null;
  $("flow").disabled=!selected.flow;
  for(const [i,p] of panes.entries()){
   const data=result[i];p.active=!!data;if(!data)continue;
   const v=p.view;v.blades=data.blades;
   if(p.model!==data.bodyKey){
    v.setModel(0,data.body,k=>data.pictures[k]);p.model=data.bodyKey;
   }
   p.clip=data.clip;v.setClip(0,p.clip);
   p.title.textContent=[selected.name,$("middle").value==="fit"?take?.source:original.clip,original.clip][i];p.title.title=p.title.textContent;
  }
  const assoc=selected.styles;
  set("desc",(selected.nicjk?"NicJK · ":"JA · ")+(selected.cut?selected.description:selected.label)+" · "+(selected.frames===1?"Held pose":selected.clock+" timing"));
  set("shared",assoc.length>1?"Shared slot · "+assoc.join(", ")+". One choice applies to every use of this animation in "+$("set").value+".":assoc.length===1?"Style family · "+assoc[0]:"Other JA animation · check its use before replacing it.");
  $("stock").querySelector(".cap").textContent=selected.nicjk?"A   /   NicJK extension":"A   /   Vanilla JA";
  set("why",selected.reason||"No fitted passage here. Compare the entire original directly with the JA target.");
  set("trace",take?"Earlier excerpt only · "+take.role+" · source ticks "+take.first+"–"+take.last+" · "+(original.path===take.path?"Same source in the full pane":"Different full source selected"):"");
  set("meta",original.actor+" · "+original.frames+" ticks · "+original.tags+" · "+original.path+(original.paired?" · paired role":""));
  set("notice",!middle?($("middle").value==="fit"?"No earlier fitted passage for this slot.":"This source has no full JA conversion yet. Compare the uncut source with vanilla JA."):"");$("choose").disabled=$("keep").disabled=false;$("fitted").disabled=!take||$("middle").value!=="fit";
  timing();ready=true;rewind();fit();decision();
 }catch(e){if(token===epoch)fail(e)}
}
// A measured playback skeleton can be shared by unrelated characters.
const aliases={obiwan:"obi",obiold:"oldobi",serra_people:"serra",yoda_people:"yoda",
 knight:"jedik",sentinel:"jedis",padawan:"jedip",brute:"jedib",chancellor:"palpatine"};
const rigs={obi:"obi obiduel obicloak",oldobi:"obiold",anakin:"anakin anakinduel anakincloak anakinhooddown",
 vader:"darthvader",jedik:"jdknight_a jdknight_b",jedis:"jdsniper",jedip:"padwfem",jedib:"jdbrute_b",palpatine:"palpatine_grey"};
function character(){
 const key=$("set").value.replace(/^rots_humanoid_/,"");
 return aliases[key]||key;
}
function belongs(c,actor=character()){
 if(!c)return false;
 const prefix=c.clip.toLowerCase().replace(/^rv_/,"").split("_")[0];
 if(prefix!==actor&&!(actor==="oldobi"&&prefix==="obiold"))return false;
 // A grapple file can be named for the attacker while animating the victim.
 return c.folder!=="grapple"||(rigs[actor]||actor).split(" ").includes(c.actor);
}
function inScope(c){return $("everyone").checked||belongs(c)}
function populateSources(path){
 const q=$("query").value.toLowerCase().trim().split(/\s+/),owner=$("owner").value;
 const found=db.sources.filter(c=>inScope(c)&&(!$("convertedOnly").checked||c.mapped)&&(!$("sourceType").value||c.groups.includes($("sourceType").value))&&(!owner||c.folder===owner)&&q.every(w=>c.search.includes(w)));
 options("source",found.map(c=>[c.path,c.clip+" · "+c.folder+" · "+format(c.seconds)+(c.mapped?" · JA":"")]),path);
 set("sourceCount",found.length+" / "+db.sources.length);
}
function follow(){
 if(!selected)return;
 const pick=activeTake();
 if(!pick)return;
 if(!belongs(sourceMap.get(pick.path)))$("everyone").checked=true;
 $("query").value="";$("owner").value="";$("sourceType").value="";
 populateSources(pick.path);
}
function goSlot(restore=true,keepAction=false){
 selected=slotMap.get($("slot").value);
 if(!selected){ready=false;set("matches","· 0");epoch++;set("notice","No matching JA slots. Try All actions and All JA slots.");for(const b of ["choose","fitted","keep","undo"])$(b).disabled=true;return}
 $("undo").disabled=false;
 const rec=restore&&decisions[identity()];
 options("take",selected.picks.length?selected.picks.map((p,i)=>[p.key,(i+1)+" · "+p.source+"  ["+p.first+"–"+p.last+"]"]):[["","No fitted passage"]],rec?.pickKey);
 $("take").disabled=$("pair").disabled=!selected.picks.length;
 $("note").value=rec?.note||"";
 if(rec?.kind==="fitted")$("middle").value="fit";
 if(rec?.kind==="full")$("middle").value="full";
 if(!rec&&!$("pin").checked){$("mode").value="raw";$("rate").value=$("speed").value=1;}
 if($("pin").checked&&$("source").value){
  // Keep the user's audition in place when changing the destination.
 }else if(rec?.kind==="full"&&inScope(sourceMap.get(rec.path))){
  $("mode").value=rec.mode;$("rate").value=$("speed").value=rec.adjust;
  $("owner").value="";$("query").value="";$("sourceType").value="";$("convertedOnly").checked=false;populateSources(rec.path);
 }else if(rec?.kind==="fitted"&&activeTake()&&inScope(sourceMap.get(activeTake().path)))follow();
 else if(keepAction){populateSources();preferSource()}
 else matchAction();
 show();
}
function sourceType(c){
 const v=c.clip.toLowerCase(),list=[];
 const test=(regex,label)=>{if(regex.test(v))list.push(label)};
 const nav=v.includes("_nav_"),attack=/atk|attack|slash|slice|_cut|kick|stab|impale/.test(v);
 if(attack)list.push("Attacks");
 if(!attack){
  test(/block|blore|parry|shunt|deflect|blastdef|guard|reversal/,"Defense");
  test(/block[12]?_(hi|l|r|lowl|lowr)(?:_ck)?$/,"Blocks");
  test(/blore|parry|shunt|reversal/,"Parries and counters");
  test(/blastdef|deflect/,"Deflections");
  if(nav){
   test(/_nav_(?:(?:alt)?(?:frc)?stalk_?idle|altidle|idle(?:_combat|_alt)?|combatidle)(?:_ck)?$/,"Stances");
   test(/run|sprint|dash/,"Runs");
   if(!/idle|tostalk/.test(v))test(/walk|stalk|strafe|locomot/,"Walks");
   test(/stalk[lr]|strafe/,"Strafes");
   test(/trns|tostalk|_to_/,"Transitions");
   test(/climb|ledge/,"Climbing");
   test(/turn/,"Turns");
  }
  test(/jump|fall|land|inair|leap|flip/,"Jumps");
  test(/land|jump_out|jumpend/,"Landings");
  test(/inair|jump_middle|jumpmid|fall_?loop/,"Airborne");
  test(/dodge|evade|roll|cartwheel|flip/,"Evasion");
  test(/hit|knock|pain|down|react|stun|juggle|_kd_|death/,"Reactions");
  test(/_kd_|knockdown|getup/,"Knockdowns and getups");
  if(!/_kd_|block|blastdef/.test(v))test(/idle/,"Idles");
 }
 if(!v.includes("nokick"))test(/kick/,"Kicks");
 test(/frc|force|push|pull|lightning|heal/,"Force");
 test(/saberthrow|sbrthr|saberon|saberoff/,"Saber handling");
 test(/grab|grapple|_lock|saberlock/,"Grapples");
 test(/taunt|angry|gesture|dance/,"Gestures");
 test(/riding|mounted/,"Mounted");
 if(c.paired)list.push("Paired");
 if(!list.length)list.push("Other");
 return list;
}
const matchesJA={
 "Directional cuts":"Attacks","Attack starts":"Attacks","Recoveries":"Attacks",
 "Special attacks":"Attacks",Katas:"Attacks",Kicks:"Kicks",
 Stances:"Stances",Idles:"Idles",Blocks:"Blocks",Parries:"Parries and counters",
 "Broken parries":"Parries and counters",Knockaways:"Defense",Bounces:"Defense",
 Deflections:"Deflections","Reflected attacks":"Deflections","Saber locks":"Grapples",
 "Saber handling":"Saber handling","Draw and put away":"Saber handling",
 "Force actions":"Force","Hit reactions":"Reactions","Rolls and dodges":"Evasion",
 "Knockdowns and getups":"Knockdowns and getups","Taunts and gestures":"Gestures",
 "Ledges and climbing":"Climbing","Mounted attacks":"Mounted",Acrobatics:"Evasion",
 Runs:"Runs",Walks:"Walks",Strafes:"Strafes",Transitions:"Transitions",Turns:"Turns",
 Jumps:"Jumps",Airborne:"Airborne",Landings:"Landings"
};
function matchAction(){
 const category=$("group").value||selected.groups[0];
 const filter=matchesJA[category]||"";
 $("query").value="";$("sourceType").value=filter;
 const pick=activeTake();
 if(filter==="Attacks"&&pick)$("owner").value="";
 populateSources();
 if(!$("source").options.length){$("owner").value="";populateSources()}
 preferSource();
}
function preferSource(){
 const filter=$("sourceType").value,pick=activeTake(),actor=character();
 const candidates=Array.from($("source").options,opt=>sourceMap.get(opt.value));
 const ideal={Stances:/_nav_(idle_combat|combatidle|idle)$/,Idles:/_nav_(idle|altidle|idle_combat)$/,Runs:/_nav_run(_loop)?$/,Walks:/_nav_walk$/,Jumps:/_nav_jump_in$/,Blocks:/_block_hi$/,Strafes:/_nav_stalkl$/}[filter];
 const score=c=>(belongs(c,actor)?100:0)+(c.actor===actor?5:0)+(ideal?.test(c.clip)?20:0)+(c.mapped?10:0);
 const preferred=(filter==="Attacks"&&candidates.find(c=>c.path===pick?.path))||
  candidates.reduce((best,c)=>!best||score(c)>score(best)?c:best,null);
 if(preferred)$("source").value=preferred.path;
}
function related(){
 if(!selected)return;
 matchAction();show();
}
function targets(wanted){
 const style=$("style").value,q=$("find").value.toLowerCase().trim(),group=$("group").value;
 const applicable=s=>style==="All"||s.styles.includes(style);
 let available=db.slots.filter(s=>applicable(s)&&(!group||s.groups.includes(group))&&
   (s.name+" "+s.description+" "+s.label+" "+s.groups.join(" ")).toLowerCase().includes(q));
 set("matches","· "+available.length);
 options("slot",available.map(s=>[s.name,s.name+" · "+(s.frames===1?"hold":format(s.ms/1000))]),wanted);
 goSlot();
}
function bump(id,n,callback){
 const el=$(id);if(!el.options.length)return;
 el.selectedIndex=(el.selectedIndex+n+el.options.length)%el.options.length;callback();
}
function persist(){
 try{localStorage.setItem(storage,JSON.stringify(decisions))}catch(e){set("notice","Browser storage unavailable. Export decisions to retain picks.")}
 decision();shelf();
}
function choose(kind){
 if(!ready)return;
 const record={kind,target:$("set").value,slot:selected.name,fingerprint:selected.fingerprint,jaMs:selected.ms,note:$("note").value};
 if(kind==="full"){
  const adjust=Number($("speed").value);
  if(!Number.isFinite(adjust)||adjust<.05||adjust>4){set("notice","Choose a multiplier from 0.05 to 4.");return}
  Object.assign(record,{path:original.path,sha256:original.sha256,source:original.clip,first:0,last:original.frames-1,mode:$("mode").value,adjust,rate,durationMs:span*1000});
 }else if(kind==="fitted"){
  if(!take)return;
  Object.assign(record,{pickKey:take.key,id:take.id,path:take.path,source:take.source,packedSha256:take.sha,first:take.first,last:take.last,durationMs:selected.ms});
 }
 decisions[identity()]=record;persist();
}
function validate(obj){
 if(obj.version!==1||typeof obj.library!=="string"||!obj.picks||typeof obj.picks!=="object"||Array.isArray(obj.picks))throw Error("Choose a matching JA_AnimForge export");
 for(const [k,r] of Object.entries(obj.picks)){
  const s=slotMap.get(r.slot);
  if(!s||r.fingerprint!==s.fingerprint||!db.sets.includes(r.target)||k!==r.target+"/"+s.name||r.jaMs!==s.ms||typeof r.note!=="string")throw Error("Invalid destination or JA clock");
  if(r.kind==="full"){
   const c=sourceMap.get(r.path);
   if(!c||r.source!==c.clip||c.sha256!==r.sha256||r.first!==0||r.last!==c.frames-1||!["ja","flow","raw"].includes(r.mode)||!Number.isFinite(r.adjust)||r.adjust<.05||r.adjust>4)throw Error("Source or speed changed");
   const raw=Math.max(1/60,c.seconds),speed=r.adjust*(r.mode==="ja"?raw*1000/s.ms:r.mode==="flow"?raw/flowTime(s):1);
   if(!Number.isFinite(r.rate)||!Number.isFinite(r.durationMs)||Math.abs(r.rate-speed)>1e-8||Math.abs(r.durationMs-raw*1000/speed)>.001)throw Error("Timing changed");
  }else if(r.kind==="fitted"){
   if(!s.picks.some(p=>p.key===r.pickKey&&p.id===r.id&&p.sha===r.packedSha256&&p.path===r.path&&p.source===r.source&&p.first===r.first&&p.last===r.last&&r.durationMs===s.ms))throw Error("Fitted passage changed");
  }else if(r.kind!=="stock")throw Error("Unknown choice");
 }
 return obj.picks;
}
function shelf(){
 const list=$("saved");list.replaceChildren();
 for(const r of Object.values(decisions)){
  const b=document.createElement("button");
  b.textContent=r.target+" · "+r.slot+" → "+(r.source||"Keep JA");
  b.onclick=()=>{$("pin").checked=false;$("set").value=r.target;
   if(r.path&&!belongs(sourceMap.get(r.path)))$("everyone").checked=true;
   $("style").value="All";$("group").value="";$("find").value="";targets(r.slot);scrollTo(0,0)};
  list.append(b);
 }
 if(!list.children.length)list.textContent="No picks yet.";
}
function step(n){
 if(!ready)return;
 play(false);
 const frames=Math.max(1,original.frames-1);
 const delta=Math.min(span,Math.max(0,panes[2].elapsed+n*span/frames))-panes[2].elapsed;
 for(const p of panes)p.elapsed=Math.min(p.duration,Math.max(0,p.elapsed+delta));
 now=Math.min(total,Math.max(0,now+delta));render();
}
function start(){
 initPanes();
 for(const c of db.sources)c.groups=sourceType(c);
 for(const c of db.sources)c.search=[c.clip,c.folder,c.path,c.actor,c.bound_bodies,c.sequences,c.tags,c.roles].join(" ").toLowerCase();
 set("totals",db.sources.length+" ROTS clips  /  "+db.slots.length+" JA slots");
 options("set",db.sets.map(s=>[s,s]));
 options("style",["Medium","Tavion","Fast","Strong","Desann","Dual","Staff","All"].map(s=>[s,s==="All"?"All JA slots":s]));
 options("group",[["","All actions"],...db.groups.map(n=>[n,n])],"Directional cuts");
 options("sourceType",[["","All ROTS actions"],...Array.from(new Set(db.sources.flatMap(c=>c.groups))).sort().map(n=>[n,n])]);
 options("body",["kyle","jedi","luke","tavion","desann","reborn"].map(s=>[s,"JA · "+s]));
 options("owner",[["","All folders"],...[...new Set(db.sources.map(s=>s.folder))].sort().map(s=>[s,s])]);
 try{const local=localStorage.getItem(storage);if(local)decisions=validate({version:1,library:db.digest,picks:JSON.parse(local)})}catch(e){set("notice","Storage unavailable. Please export your decisions.")}
 populateSources();shelf();targets("BOTH_A2_T__B_");
 $("group").onchange=()=>{$("find").value="";targets()};
 $("related").onclick=related;
 $("pin").onchange=()=>{if(!$("pin").checked)goSlot()};
 $("style").onchange=()=>{$("find").value="";targets()};$("find").oninput=()=>targets($("slot").value);
 $("slot").onchange=()=>goSlot();
 $("set").onchange=()=>{
  if(!inScope(original))$("pin").checked=false;
  $("owner").value="";
  if($("pin").checked)populateSources(original?.path);
  goSlot(true,true);
 };
 $("everyone").onchange=()=>{
  const path=$("source").value;
  if(!inScope(original))$("pin").checked=false;
  $("owner").value="";
  populateSources(path);
  if(!$("everyone").checked&&$("source").value!==path&&!$("query").value)preferSource();
  show();
 };
 $("prev").onclick=()=>bump("slot",-1,goSlot);$("next").onclick=()=>bump("slot",1,goSlot);
 $("convertedOnly").onchange=$("sourceType").onchange=$("owner").onchange=$("query").oninput=()=>{populateSources($("source").value);show()};
 $("all").onclick=()=>{$("convertedOnly").checked=false;$("query").value="";$("owner").value="";$("sourceType").value="";populateSources($("source").value);show()};
 $("body").onchange=$("source").onchange=show;
 $("take").onchange=()=>{if(!$("pin").checked)follow();show()};$("pair").onclick=()=>{follow();show()};
 $("prior").onclick=()=>bump("source",-1,show);$("after").onclick=()=>bump("source",1,show);
 $("rate").oninput=()=>{$("speed").value=$("rate").value;timing()};
 $("speed").oninput=()=>{$("rate").value=$("speed").value;timing()};
 $("mode").onchange=timing;$("reset").onclick=()=>{$("speed").value=$("rate").value=1;$("mode").value="raw";timing()};
 $("duo").onclick=()=>{$("duo").dataset.duo=$("duo").dataset.duo==="1"?"0":"1";updateLayout();fit()};
 $("fit").onclick=$("travel").onchange=fit;
 $("guides").onchange=$("bones").onchange=$("trail").onchange=render;
 for(const b of document.querySelectorAll("[data-turn]"))b.onclick=()=>{angle=Number(b.dataset.turn);fit()};
 $("play").onclick=()=>{if(!playing&&now>=total)rewind();play(!playing)};
 $("middle").onchange=$("flow").onchange=show;$("restart").onclick=()=>{rewind();play(true)};
 $("back").onclick=()=>step(-1);$("fwd").onclick=()=>step(1);
 $("scrub").oninput=()=>{play(false);now=total*Number($("scrub").value);render()};
 $("choose").onclick=()=>choose("full");$("fitted").onclick=()=>choose("fitted");$("keep").onclick=()=>choose("stock");
 $("undo").onclick=()=>{if(selected){delete decisions[identity()];persist()}};
 $("review").onclick=()=>{$("shelf").open=true;$("shelf").scrollIntoView()};
 $("save").onclick=()=>{
  const a=document.createElement("a"),file={version:1,library:db.digest,stage:"proposals",picks:decisions};
  validate(file);a.href=URL.createObjectURL(new Blob([JSON.stringify(file,null,2)],{type:"application/json"}));
  a.download="JA_AnimForge-picks.json";a.click();setTimeout(()=>URL.revokeObjectURL(a.href),3000);
 };
 $("load").onclick=()=>$("file").click();
 $("file").onchange=async()=>{
  try{
   if(!$("file").files[0])return;
   const picks=validate(JSON.parse(await $("file").files[0].text()));
   if(Object.keys(picks).some(k=>decisions[k])&&!confirm("Replace overlapping picks from this file?"))return;
   decisions={...decisions,...picks};persist();goSlot();
  }catch(e){fail(e)}finally{$("file").value=""}
 };
 window.addEventListener("keydown",e=>{
  if(/INPUT|SELECT|BUTTON|TEXTAREA/.test(e.target.tagName))return;
  if(e.code==="Space"){e.preventDefault();$("play").click()}
  if(e.key==="ArrowLeft"||e.key==="ArrowRight"){e.preventDefault();step(e.key==="ArrowLeft"?-1:1)}
 });
 window.addEventListener("resize",fit);
 requestAnimationFrame(animate);
}
try{start()}catch(e){fail(e)}
