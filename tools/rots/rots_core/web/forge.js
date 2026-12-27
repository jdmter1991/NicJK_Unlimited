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
  for(const [m,len,start=0] of ($("guides").checked?this.blades||[]:[])){
   const pose=new Float32Array(12);
   blendPose(pose,0,m,k*12,m,next*12,x,null,0);
   function pos(d){return point(pose,0,d)}
   const from=pos(start),to=pos(len);
   if($("trail").checked&&!this.options.travel){
    for(let i=1;i<m.length/12;i++)add(point(m,i-1,len),point(m,i,len),i<=next?[.31,.79,.76]:[.22,.44,.49]);
   }
   for(const w of [-.48,-.24,0,.24,.48]){
    const shift=a=>a.map((v,j)=>v+w*[Math.cos(this.turn),Math.sin(this.turn),0][j]);
    add(shift(from),shift(to),w?[.15,.88,1]:[1,1,1]);
   }
   if(!f.clip.emitter)add(pos(-4),pos(start||3),[.8,.82,.85]);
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
// Interpolate rotations on the short arc and anchor skinning matrices at bind joints.
function rotation(m,i){
 const a=m[i],b=m[i+5],c=m[i+10],t=a+b+c;
 let q;
 if(t>0)q=[m[i+9]-m[i+6],m[i+2]-m[i+8],m[i+4]-m[i+1],1+t];
 else if(a>b&&a>c)q=[1+a-b-c,m[i+1]+m[i+4],m[i+2]+m[i+8],m[i+9]-m[i+6]];
 else if(b>c)q=[m[i+1]+m[i+4],1-a+b-c,m[i+6]+m[i+9],m[i+2]-m[i+8]];
 else q=[m[i+2]+m[i+8],m[i+6]+m[i+9],1-a-b+c,m[i+4]-m[i+1]];
 const n=Math.hypot(...q)||1;
 return q.map(v=>v/n);
}
function blendPose(out,k,a,i,b,j,t,joints,bone){
 if(t<=0||t>=1){
  const m=t<=0?a:b,at=t<=0?i:j;
  for(let n=0;n<12;n++)out[k+n]=m[at+n];
  return;
 }
 const u=rotation(a,i),v=rotation(b,j),sign=u.reduce((s,x,n)=>s+x*v[n],0)<0?-1:1;
 const q=u.map((x,n)=>x*(1-t)+v[n]*t*sign),length=Math.hypot(...q);
 const [x,y,z,w]=q.map(r=>r/length);
 const r=[1-2*(y*y+z*z),2*(x*y-z*w),2*(x*z+y*w),2*(x*y+z*w),1-2*(x*x+z*z),2*(y*z-x*w),2*(x*z-y*w),2*(y*z+x*w),1-2*(x*x+y*y)];
 for(let row=0;row<3;row++){
  const n=4*row;
  let p=a[i+n+3]*(1-t)+b[j+n+3]*t;
  for(let col=0;col<3;col++){
   const h=n+col,d=r[3*row+col];
   if(joints)p+=(a[i+h]*(1-t)+b[j+h]*t-d)*joints[3*bone+col];
   out[k+h]=d;
  }
  out[k+n+3]=p;
 }
}
async function replayMotion(rec,native,joints){
 const inputs=await Promise.all(rec.parts.map(p=>{
  const c=sourceMap.get(p.path);
  return asset(native?p.native:(p.preview||c.mapped)).then(unpack);
 }));
 const header=structuredClone(inputs[0].header),out={header};
 header.name=rec.clip;header.frames=rec.frames;header.seconds=rec.seconds;
 for(const key of Object.keys(header.arrays)){
  if(key==="way"||!inputs.every(data=>data[key])){
   delete header.arrays[key];continue;
  }
  const bones=key==="matrices"?header.arrays[key].shape[1]:1,stride=bones*12;
  const buf=out[key]=new Float32Array(rec.frames*stride);
  header.arrays[key].shape[0]=rec.frames;
  let at=0;
  for(const [index,part] of rec.parts.entries()){
   const data=inputs[index],m=data[key],base=at-stride;
   if(m.length!==stride*data.header.frames)throw Error("Incompatible replay track "+key);
   for(const [frame,weight] of part.samples){
    const f=Math.floor(frame),g=Math.min(f+1,data.header.frames-1);
    for(let b=0;b<bones;b++){
     const n=12*b,pivot=key==="matrices"?joints:null;
     blendPose(buf,at+n,m,f*stride+n,m,g*stride+n,frame-f,pivot,b);
     if(base>=0&&weight<1)blendPose(buf,at+n,buf,base+n,buf,at+n,weight,pivot,b);
    }
    at+=stride;
   }
  }
  if(at!==buf.length||!buf.every(Number.isFinite))throw Error("Invalid replay "+key);
 }
 if(native){
  // Project the recorded trajectory into the initial facing, in JA units.
  const [,,x0,y0,z0,fx,fz]=rec.parts[0].samples[0];
  const way=out.way=new Float32Array(12*rec.frames);
  let i=0;
  for(const p of rec.parts)for(const [,,x,y,z,u,v] of p.samples){
   const angle=Math.atan2(fx*v-fz*u,fx*u+fz*v),a=Math.cos(angle),b=Math.sin(angle);
   way.set([a,-b,0,-.858*((x-x0)*fz-(z-z0)*fx),b,a,0,-.858*((x-x0)*fx+(z-z0)*fz),0,0,1,.858*(y-y0)],i);
   i+=12;
  }
 }
 return out;
}
async function prepare(bodyKey,clipKey,native){
 const edited=native||clipKey===original?.mapped;
 const edit=$("edit").value;
 const rec=original?.moves&&clipKey===original.path?original:null;
 const [model,standard]=await Promise.all([asset(bodyKey),native?null:asset("ja_kyle")]);
 const body=await unpack(model.body),blades=[];
 const clip=rec?await replayMotion(rec,native,body.joints):await unpack(await asset(clipKey));
 if(!native){
  const count=clip.header.frames,stride=clip.header.arrays.matrices.shape[1]*12;
  const data=new Float32Array(count*(stride+12));
  for(let i=0;i<count;i++){
   data.set(clip.matrices.subarray(i*stride,(i+1)*stride),i*(stride+12));
   data.set(clip.weapon.subarray(i*12,(i+1)*12),i*(stride+12)+stride);
  }
  clip.matrices=data;clip.header.arrays.matrices.shape[1]++;
  if(!edited||rec||original.hands==null||original.hands.includes("r"))blades.push([clip.emitter,40]);
  const converted=edited;
  if(clip.offhand&&(converted||$("style").value==="Dual"||selected.styles.join("")==="Dual"||selected.style==="Dual"))blades.push([clip.offhand,40]);
  if(!converted&&(selected.style==="Staff"||selected.styles.join("")==="Staff"||($("style").value==="Staff"&&selected.styles.includes("Staff"))))blades.push([clip.weapon,-40]);
 }else{
  for(const k of Object.keys(clip))if(/^blade\d+$/.test(k)){
   const markers=k==="blade1"&&original?.nativeBlade;
   blades.push([clip[k],markers?markers[1]:40,markers?markers[0]:0]);
  }
 }
 if(body.header.bones.length!==clip.header.arrays.matrices.shape[1])throw Error("Body and motion disagree");
 if(edited)reflectPose(body,clip,edit);
 return {body,bodyKey,clip,blades,pictures:(standard||model).pictures};
}
function activeTake(){return selected?.picks.find(x=>x.key===$("take").value)}
function flowTime(slot=selected){return (slot.flow||[slot]).reduce((sum,v)=>sum+v.ms,0)/1000}
function fullDuration(){return Math.max(1/60,original.seconds)}
function timing(){
 markFavorite();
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
 if(original.moves){
  const tick=Math.round(panes[2].elapsed/span*(original.frames-1));
  let found=false;
  for(const btn of $("segments").children){
   const on=!found&&tick<Number(btn.dataset.end);
   if(on!==btn.classList.contains("current"))btn.classList.toggle("current",on);
   if(on)found=true;
  }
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
 set("decision",rec?(rec.kind==="stock"?"Keep JA":rec.kind==="full"?(mirrors[rec.mirror||"none"]+" · ")+(sourceMap.get(rec.path)?.fullName||rec.path)+" · "+rec.rate.toFixed(3)+"×":"Fitted · "+rec.source)+(rec.note?" · "+rec.note:""):"Undecided");
 set("review","Saved picks · "+Object.keys(decisions).length);
}
function fail(err){set("notice",err.message||String(err));console.error(err)}
async function show(){
 const token=++epoch;ready=false;markFavorite();
 $("choose").disabled=$("fitted").disabled=$("keep").disabled=true;
 if(!selected){set("notice","No matching JA slots.");return}
 take=activeTake();original=sourceMap.get($("source").value);
 auditionNote();
 sourceSummary();timelineBar();
 if(original?.moves||$("edit").value!=="none")$("middle").value="full";
 set("choose",original?.moves?"Pick replay":"Pick full ROTS");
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
  set("meta",original.moves?original.tags+" · "+original.frames+" ticks":original.actor+" · "+original.frames+" ticks · "+original.tags+" · "+original.path+(original.paired?" · paired role":""));
  set("notice",!middle?($("middle").value==="fit"?"No earlier fitted passage for this slot.":"This source has no full JA conversion yet. Compare the uncut source with vanilla JA."):(original.warning||""));$("choose").disabled=$("keep").disabled=false;$("fitted").disabled=!take||$("middle").value!=="fit";
  timing();ready=true;markFavorite();rewind();fit();decision();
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
 if(c.moves)return c.family===actor;
 const prefix=c.clip.toLowerCase().replace(/^rv_/,"").split("_")[0];
 if(prefix!==actor&&!(actor==="oldobi"&&prefix==="obiold"))return false;
 // A grapple file can be named for the attacker while animating the victim.
 return c.folder!=="grapple"||(rigs[actor]||actor).split(" ").includes(c.actor);
}
// Preserve old favorite and plan IDs, but never offer cloth overlays as body moves.
const bodyClips=db.sources.filter(c=>!c.cloakOnly);
function inScope(c){return !!c&&!c.cloakOnly&&($("set").value==="nicjk_humanoid"||$("everyone").checked||belongs(c))}
// Names are browsing aids. Keep the exact resource path as the option value.
const cast={
 anakin:"Anakin Skywalker",obi:"Obi-Wan Kenobi",oldobi:"Obi-Wan Kenobi (Old)",
 dooku:"Count Dooku",mace:"Mace Windu",cin:"Cin Drallig",vader:"Darth Vader",
 serra:"Serra Keto",yoda:"Yoda",grievous:"General Grievous",palpatine:"Chancellor Palpatine",
 jedik:"Jedi Knight",jedis:"Jedi Sentinel",jedip:"Jedi Padawan",jedib:"Jedi Brute",
 gbguard:"Grievous Bodyguard",bdroid:"Battle Droid",sbdroid:"Super Battle Droid",
 ddroid:"Destroyer Droid",gpdroid:"Grapple Droid",crdroid:"Crab Droid",bzd:"Buzz Droid",
 ctroop:"Clone Trooper",assassin:"Clone Assassin",r2d2:"R2-D2",c3p0:"C-3PO",airbd:"Air Battle Droid",
 airblaze:"Airborne Clone",cwalker:"Clone Walker",clncom:"Clone Commander",nbrute:"Neimoidian Brute",
 nguard:"Neimoidian Guard",nscout:"Neimoidian Scout",nemaid:"Neimoidian Aide",
 wat:"Wat Tambor",runeh:"Rune Haako",test:"Test motions",gb:"Paired moves",gr:"Paired moves"
};
const words={
 atmpt:"Attempt",sfo:"Opening Attack",sfl:"Linking Attack",sfe:"Finishing Attack",bfo:"Back Opening Attack",
 altfo:"Alternate Opening Attack",altso:"Alternate Opening Attack",rtosso:"Running Opening Attack",leftslash:"Left Slash",rightslash:"Right Slash",forcepull:"Force Pull",hitnoimpale:"Hit Without Impale",
 frcstalkf:"Force Walk Forward",stalkidle:"Combat Idle",jumpreact:"Jump Reaction",jumpu:"Jump Up",
 atk:"Attack",att:"Attack",atkdf:"Attack Deflection",nav:"Movement",alt:"Alternate",frc:"Force",
 altidle:"Alternate Idle",combatidle:"Combat Idle",frcrun:"Force Run",stalk:"Combat Walk",
 altdodge:"Alternate Dodge",altjump:"Alternate Jump",rjump:"Running Jump",altstalk:"Alternate Combat Walk",
 frcstalk:"Force Walk",altfrcstalk:"Alternate Force Walk",altblock:"Alternate Block",
 blockshunt:"Block Shunt",altblockshunt:"Alternate Block Shunt",blore:"Block Reaction",
 altblore:"Alternate Block Reaction",blastdef:"Blaster Deflection",hitre:"Hit Reaction",
 althitre:"Alternate Hit Reaction",kd:"Knockdown",lnch:"Launch",frcpush:"Force Push",
 frcgrab:"Force Grab",saberlock:"Saber Lock",sbrlck:"Saber Lock",sbrthr:"Saber Throw",
 sbrthrw:"Saber Throw",saberthrow:"Saber Throw",frcsweep:"Force Sweep",frcrush:"Force Rush",
 l:"Left",r:"Right",f:"Forward",b:"Back",hi:"High",lo:"Low",lowr:"Low Right",lowl:"Low Left",
 trns:"Transition",meshanim:"Facial Animation",ck:"Cloak",gb:"Grapple B",gr:"Grapple R",
 in:"Start",out:"End",inair:"In Air",ongroundidle:"On Ground Idle",grnd:"Ground",ltn:"Lightning",
 jumpbeg:"Jump Start",jumpmid:"Jump Airborne",jumpend:"Jump Landing",backflip:"Back Flip",
 shieldup:"Shield Up",shielddown:"Shield Down",armcutstab:"Arm Cut and Stab",armcutstb:"Arm Cut and Stab",
 jumpkick:"Jump Kick",flipkick:"Flip Kick",jumpatk:"Jump Attack",jumpcrescent:"Jump Crescent",
 altjumpcrescent:"Alternate Jump Crescent",combat:"Combat",idle:"Idle",loop:"Loop",
 fo:"Opening Attack",so:"Opening Attack",sso:"Opening Attack",fl:"Linking Attack",sl:"Linking Attack",
 ssl:"Linking Attack",fe:"Finishing Attack",se:"Finishing Attack",sse:"Finishing Attack",
 gfe:"Finishing Attack",gse:"Finishing Attack",gf:"Ground Finisher",altgf:"Alternate Ground Finisher"
};
function readable(t){
 const [,base,n]=t.toLowerCase().match(/^(.*?)(\d*)$/);
 const direction=base.match(/^((?:alt)?(?:frc)?(?:stalk|dodge|strafe|idle|walk|run)|airdodge)([flrb])$/);
 const value=words[base]||(direction?readable(direction[1])+" "+words[direction[2]]:
  base==="v"&&n?"Variant":base.charAt(0).toUpperCase()+base.slice(1));
 return (value+(n?" "+n:"")).trim();
}
function describe(c){
 let id=c.clip.toLowerCase().replace(/^rv_/,""),[lead,...parts]=id.split("_").filter(Boolean);
 if(lead==="obiold")lead="oldobi";
 const role=c.folder==="grapple"&&!belongs(c,lead);
 const body=Object.keys(rigs).find(k=>rigs[k].split(" ").includes(c.actor))||c.actor;
 c.family=role?body:lead;
 c.performer=cast[c.family]||readable(c.family);
 if(role)c.performer+=" (Partner)";
 const cloak=parts.at(-1)==="ck";
 if(cloak)parts.pop();
 const kind=parts[0];
 let name=parts.map(readable).join(" ");
 if(kind==="nav"&&parts.length>1)name=parts.slice(1).map(readable).join(" ");
 if(kind==="atk"&&parts.length>1){
  const code=parts[1];
  const seq=c.sequences.split(" | ").find(x=>x.toLowerCase().startsWith(code+"_")&&!/_GU$/.test(x));
  if(seq&&/^(?:s?[fs][ole]|g[fs]e)\d*$/.test(code)){
   const detail=seq.slice(code.length+1).replace(/([a-z])([A-Z])/g,"$1 $2").split(/[ _]+/).map(readable).join(" ");
   name=readable(code)+" · "+detail;
  }else if(/Attack/.test(readable(code)))name=parts.slice(1).map(readable).join(" ");
 }
 if(kind==="nav"&&parts[1]==="idle"&&parts[2]==="combat")name="Combat Idle";
 c.motion=(name||"Motion")+(cloak?" (Cloak)":"");
 c.fullName=c.performer+" · "+c.motion;
}
const fullGroup="Full moves & combos",comboGroup="Recorded combos",singleGroup="Recorded moves";
const recordings=db.combos||[];
function indexLibrary(){
 for(const c of db.sources){
  c.groups=sourceType(c);describe(c);
  if(c.groups.includes("Attacks")||c.groups.includes("Force")||c.groups.includes("Grapples"))c.groups.push(fullGroup);
 }
 for(const r of recordings){
  const clips=r.parts.map(p=>sourceMap.get(p.path));
  if(!clips.every((c,i)=>c&&c.sha256===r.parts[i].sha256))throw Error("Recording source mismatch");
  r.actor=r.family;r.performer=cast[r.family]||readable(r.family);
  r.groups=[fullGroup,r.moves.length>1?comboGroup:singleGroup];
  r.folder="Recordings";r.sequences=r.clip;
  r.key=r.path;r.mapped=clips.every(c=>c.mapped)?r.path:undefined;
  r.tags="Recorded at 60 Hz · "+r.recording;
  r.steps=r.parts.map((p,i)=>({name:clips[i].motion,clip:clips[i].clip,sequence:p.sequence,count:p.samples.length}));
  r.motion=(r.moves.length>1?"Combo ×"+r.moves.length:"Gameplay")+" · "+r.moves.map(s=>s.replace(/([a-z])([A-Z])/g,"$1 $2").split(/[ _]+/).map(readable).join(" ")).join(" → ");
  r.fullName=r.performer+" · "+r.motion;
  sourceMap.set(r.path,r);
 }
 for(const c of sourceMap.values())c.search=[c.fullName,c.clip,c.folder,c.path,c.actor,c.bound_bodies,c.sequences,c.tags,c.roles,c.steps?.map(t=>t.clip).join(" ")].join(" ").toLowerCase();
}
function timelineBar(){
 const box=$("segments");
 box.replaceChildren();box.hidden=!original?.steps;
 if(box.hidden)return;
 const rec=original;
 let tick=0;
 for(const step of rec.steps){
  const first=tick;
  const btn=document.createElement("button");
  btn.textContent=step.name;
  btn.title=step.sequence+" · "+step.clip+" · "+step.count+" ticks";
  btn.onclick=()=>{
   if(!ready||original!==rec)return;
   play(false);
   now=span*first/(rec.frames-1);
   for(const p of panes)p.elapsed=Math.min(p.duration,now);
   render();
  };
  tick+=step.count;btn.dataset.end=tick;box.append(btn);
 }
}
let suggestion=null;
const byName=new Intl.Collator("en",{numeric:true,sensitivity:"base"});
function rankSource(c,filter,actor,pick){
 const review=auditions[$("audition").value];
 if(review?.slot===selected&&review?.clip===c)return {c,score:3000,reason:"Choreography pick"};
 const ideal={Stances:/_nav_(idle_combat|combatidle|idle)$/,Idles:/_nav_(idle|altidle|idle_combat)$/,
  Runs:/_nav_run(_loop)?$/,Walks:/_nav_walk$/,Jumps:/_nav_jump_in$/,Landings:/_nav_jump_out$/,
  Airborne:/_nav_jump_middle$/,Strafes:/_nav_stalkl$/}[filter];
 const own=belongs(c,actor),known=filter==="Attacks"&&c.path===pick?.path;
 const dir=selected?.name.match(/_(TR|TL|BR|BL|T_|_R|_L)$/)?.[1];
 const side={TR:"r",TL:"l",BR:"lowr",BL:"lowl",T_:"hi",_R:"r",_L:"l"}[dir]||"hi";
 const guard=["Blocks","Parries and counters"].includes(filter)&&c.clip.endsWith("_"+side);
 const match=guard||ideal?.test(c.clip);
 const reason=c.moves?"Recorded gameplay":known?"Earlier shortlist":match?"Motion name match":filter?"Category match":"Browsing suggestion";
 const score=(own?1000:0)+(known?500:0)+(match?120:0)+(c.mapped?40:0)+(c.actor===actor?10:0)+(c.moves?80+Math.min(4,c.moves.length)*6+(/^(FO|SO|SFO|SSO)_/.test(c.moves[0])?24:0):0)
  +(/_atk_/.test(c.clip)&&filter==="Attacks"?12:0)+(/opening/.test(c.roles)?6:0)
  -(/_alt|_ck$/.test(c.clip)?3:0)-(c.paired?5:0);
 return {c,score,reason};
}
function populateSources(path){
 refreshActions();
 const q=$("query").value.toLowerCase().trim().split(/\s+/),owner=$("owner").value;
 const filter=$("sourceType").value,actor=character(),pick=activeTake();
 const pool=filter===fullGroup?[...sourceMap.values()].filter(c=>!c.cloakOnly):[singleGroup,comboGroup].includes(filter)?recordings:bodyClips;
 const found=pool.filter(c=>inScope(c)&&(!$("convertedOnly").checked||c.mapped)&&(!filter||c.groups.includes(filter))&&(!owner||c.folder===owner)&&q.every(w=>c.search.includes(w)));
 const buckets=new Map();
 for(const c of found){
  if(!buckets.has(c.performer))buckets.set(c.performer,[]);
  buckets.get(c.performer).push(rankSource(c,filter,actor,pick));
 }
 const groups=[...buckets].sort(([a],[b])=>Number(b===cast[actor])-Number(a===cast[actor])||byName.compare(a,b));
 const list=$("source"),fragment=document.createDocumentFragment();
 suggestion=null;
 for(const [name,items] of groups){
  const best=items.reduce((a,b)=>a.score>=b.score?a:b);
  if(!suggestion||best.score>suggestion.score)suggestion=best;
  items.sort((a,b)=>Number(b.c.category===best.c.category)-Number(a.c.category===best.c.category)||byName.compare(a.c.category,b.c.category)||Number(b===best)-Number(a===best)||byName.compare(a.c.motion,b.c.motion)||byName.compare(a.c.clip,b.c.clip));
  let group,category;
  for(const item of items){
   const c=item.c;
   if(category!==c.category){
    category=c.category;
    group=document.createElement("optgroup");
    group.label=name+" · "+category+" ("+items.filter(i=>i.c.category===category).length+")";
    fragment.append(group);
   }
   const option=new Option((item===best?"★ ":"")+c.motion+(c.moves?"":" · "+c.clip)+" · "+format(c.seconds)+(c.mapped?" · JA":""),c.path);
   option.title=c.fullName+" · "+c.path;
   group.append(option);
  }
 }
 list.replaceChildren(fragment);
 if(path&&found.some(c=>c.path===path))list.value=path;
 else preferSource();
 set("sourceCount",found.length+" / "+pool.length);
}
function preferSource(){
 if(suggestion)$("source").value=suggestion.c.path;
}
function sourceSummary(){
 const path=$("source").value,c=sourceMap.get(path);
 $("sourceInfo").hidden=!c;
 if(!c)return;
 const active=suggestion?.c===c;
 set("fullName",c.fullName);
 set("clipId",c.moves?c.steps.map(t=>t.clip).join(" → "):c.clip);
 $("source").title=c.fullName+" · "+c.path;
 $("suggest").disabled=!suggestion||active;
 set("suggest",active?"★ Suggested":"★ Preview suggestion");
 set("basis",active?suggestion.reason:suggestion?.c.fullName||"");
 $("suggest").title=suggestion?suggestion.c.fullName+" · "+suggestion.reason:"";
}
function follow(){
 if(!selected)return;
 const pick=activeTake();
 if(!pick)return;
 if(!belongs(sourceMap.get(pick.path)))$("everyone").checked=true;
 $("query").value="";$("owner").value="";$("sourceType").value="";
 populateSources(pick.path);
}
function goSlot(restore=true,keepAction=false,auditionItem=null){
 selected=slotMap.get($("slot").value);
 if(!selected){auditionNote();$("sourceInfo").hidden=true;ready=false;markFavorite();set("matches","· 0");epoch++;set("notice","No matching JA slots. Try All actions and All JA slots.");for(const b of ["choose","fitted","keep","undo"])$(b).disabled=true;return}
 $("undo").disabled=false;
 const rec=restore&&decisions[identity()];
 if(!$("pin").checked)$("edit").value=rec?.kind==="full"&&inScope(sourceMap.get(rec.path))?rec.mirror||"none":"none";
 options("take",selected.picks.length?selected.picks.map((p,i)=>[p.key,(i+1)+" · "+p.source+"  ["+p.first+"–"+p.last+"]"]):[["","No fitted passage"]],rec?.pickKey);
 $("take").disabled=$("pair").disabled=!selected.picks.length;
 $("note").value=rec?.note||"";
 if(rec?.kind==="fitted")$("middle").value="fit";
 if(rec?.kind==="full")$("middle").value="full";
 if(!rec&&!$("pin").checked){$("mode").value="raw";$("rate").value=$("speed").value=1;}
 if(auditionItem){
  populateSources(auditionItem.clip.path);
 }else if($("pin").checked&&$("source").value){
  populateSources($("source").value);
 }else if(rec?.kind==="full"&&inScope(sourceMap.get(rec.path))){
  $("mode").value=rec.mode;$("rate").value=$("speed").value=rec.adjust;
  $("owner").value="";$("query").value="";$("sourceType").value="";$("convertedOnly").checked=false;if(sourceMap.get(rec.path)?.moves)$("sourceType").value=fullGroup;populateSources(rec.path);
 }else if(rec?.kind==="fitted"&&activeTake()&&inScope(sourceMap.get(activeTake().path)))follow();
 else if(keepAction){populateSources();preferSource()}
 else matchAction();
 show();
}
const actionSections=[
 ["Full playback",[comboGroup,singleGroup,fullGroup]],
 ["Saber attacks",["Attacks","Special attacks","Aerial attacks","Running attacks","Follow-ups","Kicks","Saber handling"]],
 ["Guards and counters",["Defense","Blocks","Standard blocks","Alternate blocks","Parries and counters","Deflections"]],
 ["Idle and movement",["Stances","Idles","Walks","Runs","Strafes","Transitions","Turns","Evasion","Climbing","Mounted"]],
 ["Jump and fall",["Jumps","Airborne","Landings"]],
 ["Force and grapples",["Force","Grapples","Paired"]],
 ["Reactions and scenes",["Reactions","Knockdowns and getups","Deaths","Gestures","Intro and outro"]],
 ["Other",["Facial layers","Cloak layers","Other"]]
];
function refreshActions(){
 const menu=$("sourceType"),current=menu.value,counts=new Map();
 let all=0;
 for(const c of sourceMap.values()){
  if(c.cloakOnly||!inScope(c)||($("convertedOnly").checked&&!c.mapped))continue;
  if(!c.moves)all++;
  for(const name of c.groups)counts.set(name,1+(counts.get(name)||0));
 }
 const frag=document.createDocumentFragment();
 frag.append(new Option("All ROTS actions ("+all+")",""));
 for(const [title,labels] of actionSections){
  const g=document.createElement("optgroup");g.label=title;
  for(const label of labels){
   const count=counts.get(label)||0;
   const o=new Option(label+" ("+count+")",label);
   o.disabled=!count;g.append(o);
  }
  frag.append(g);
 }
 menu.replaceChildren(frag);menu.value=current;
}
function motionCategory(c){
 if(c.moves)return c.groups[1];
 return ["Alternate blocks","Standard blocks","Parries and counters","Deflections","Blocks","Defense","Special attacks","Aerial attacks","Running attacks","Follow-ups","Kicks","Attacks","Stances","Transitions","Landings","Airborne","Jumps","Strafes","Walks","Runs","Evasion","Deaths","Knockdowns and getups","Grapples","Reactions"].find(g=>c.groups.includes(g))||c.groups[0];
}
function sourceType(c){
 const v=c.clip.toLowerCase(),list=[];
 const test=(regex,label)=>{if(regex.test(v))list.push(label)};
 const nav=v.includes("_nav_"),attack=/atk|attack|slash|slice|_cut|kick|stab|impale/.test(v);
 if(c.folder.endsWith("_facialanim")||v.includes("_meshanim_"))return ["Facial layers"];
 if(c.folder==="cloak"&&v.endsWith("_ck")&&v!=="vader_atk_valor_ck")return ["Cloak layers"];
 if(attack){
  list.push("Attacks");
  test(/special|valor/,"Special attacks");
  test(/jump|air|leap/,"Aerial attacks");
  test(/run|dash/,"Running attacks");
  test(/atkdf|follow/,"Follow-ups");
 }
 test(/_(intro|outro)/,"Intro and outro");
 test(/death|_die/,"Deaths");
 if(!attack){
  test(/block|blore|parry|shunt|deflect|blastdef|guard|reversal/,"Defense");
  test(/block[12]?_(hi|l|r|lowl|lowr)(?:_ck)?$/,"Blocks");
  test(/_altblock[12]?_/,"Alternate blocks");
  test(/_block[12]?_/,"Standard blocks");
  test(/blore|parry|shunt|reversal/,"Parries and counters");
  test(/blastdef|deflect/,"Deflections");
  if(nav){
   test(/_nav_(?:(?:alt)?(?:frc)?stalk_?idle(?:alt)?|altidle|idle(?:alt|_combat|_alt)?|combatidle)(?:_ck)?$/,"Stances");
   test(/run|sprint|dash/,"Runs");
   if(!/idle|tostalk|trns/.test(v))test(/walk|stalk|strafe|locomot/,"Walks");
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
function related(){
 if(!selected)return;
 matchAction();show();
}
function targets(wanted,auditionItem=null){
 const style=$("style").value,q=$("find").value.toLowerCase().trim(),group=$("group").value;
 const applicable=s=>style==="All"||s.styles.includes(style);
 let available=db.slots.filter(s=>applicable(s)&&(!group||s.groups.includes(group))&&
   (s.name+" "+s.description+" "+s.label+" "+s.groups.join(" ")).toLowerCase().includes(q));
 set("matches","· "+available.length);
 options("slot",available.map(s=>[s.name,s.label+" · "+s.name+" · "+(s.frames===1?"hold":format(s.ms/1000))]),wanted);
 goSlot(!auditionItem,false,auditionItem);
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
  Object.assign(record,{mirror:$("edit").value,path:original.path,sha256:original.sha256,source:original.clip,first:0,last:original.frames-1,mode:$("mode").value,adjust,rate,durationMs:span*1000});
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
   if(!Object.hasOwn(mirrors,r.mirror??"none")||!c||r.source!==c.clip||c.sha256!==r.sha256||r.first!==0||r.last!==c.frames-1||!["ja","flow","raw"].includes(r.mode)||!Number.isFinite(r.adjust)||r.adjust<.05||r.adjust>4)throw Error("Source or speed changed");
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
  b.textContent=r.target+" · "+r.slot+" → "+((r.mirror&&r.mirror!=="none"?mirrors[r.mirror]+" · ":"")+(r.source||"Keep JA"));
  b.onclick=()=>{$("pin").checked=false;$("set").value=r.target;
   $("everyone").disabled=r.target==="nicjk_humanoid";$("everyone").checked=$("everyone").disabled;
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
const favKey=storage+":favorites";
let favorites=[];
const mirrors={none:"Original",full:"Mirror full animation",legs:"Mirror legs only"};
function favId(r){return JSON.stringify([r.slot,r.path,r.mirror||"none",r.mode,r.adjust])}
function favNow(){
 return {slot:selected?.name,path:original?.path,mirror:$("edit").value,mode:$("mode").value,adjust:Number($("speed").value)};
}
function markFavorite(){
 const active=favorites.some(r=>favId(r)===favId(favNow()));
 set("heart",active?"♥ Favorited":"♡ Favorite");
 $("heart").classList.toggle("loved",active);
 $("heart").disabled=!ready||!original;
 set("favorites","Favorites · "+favorites.length);
}
function checkedFavorites(list){
 if(!Array.isArray(list))throw Error("Invalid favorites list");
 for(const r of list){
  const c=sourceMap.get(r.path);
  if(!c||c.sha256!==r.sha256||!slotMap.has(r.slot)||!Object.hasOwn(mirrors,r.mirror)||
   !["raw","ja","flow"].includes(r.mode)||!Number.isFinite(r.adjust)||r.adjust<.05||r.adjust>4)throw Error("Unknown favorite or invalid speed");
 }
 return list;
}
function previewFavorite(r,useCurrent){
 const c=sourceMap.get(r.path);
 $("pin").checked=false;
 if(!useCurrent||!selected){
  $("style").value="All";$("group").value="";$("find").value="";targets(r.slot);
 }
 $("everyone").checked=!belongs(c);
 $("convertedOnly").checked=false;$("query").value=$("owner").value="";
 $("sourceType").value=c.moves?fullGroup:"";
 populateSources(c.path);
 $("mode").value=r.mode;$("rate").value=$("speed").value=r.adjust;$("edit").value=r.mirror;
 $("middle").value="full";
 $("favPanel").open=false;
 show();scrollTo(0,0);
}
function favoriteList(){
 markFavorite();
 const list=$("favList");list.replaceChildren();
 const sorted=[...favorites].sort((a,b)=>byName.compare(sourceMap.get(a.path).fullName,sourceMap.get(b.path).fullName));
 for(const r of sorted){
  const c=sourceMap.get(r.path),row=document.createElement("div"),title=document.createElement("div");
  row.className="row favRow";title.className="grow";title.textContent=c.fullName+(c.cloakOnly?" · Archived cloak layer":"");
  const detail=document.createElement("small");
  detail.textContent=r.slot+" · "+mirrors[r.mirror]+" · "+({raw:"ROTS",ja:"JA cut",flow:"JA flow"})[r.mode]+" × "+r.adjust;
  title.append(document.createElement("br"),detail);row.append(title);
  for(const [label,action] of [["Preview",()=>previewFavorite(r,false)],["Use current slot",()=>previewFavorite(r,true)],["Remove",()=>{favorites=favorites.filter(x=>x!==r);saveFavorites()}]]){
   const b=document.createElement("button");b.textContent=label;b.onclick=action;b.disabled=!!c.cloakOnly&&label!=="Remove";row.append(b);
  }
  list.append(row);
 }
 if(!sorted.length)list.textContent="Choose Favorite beside a ROTS clip to add it here.";
}
function saveFavorites(){
 favoriteList();
 try{localStorage.setItem(favKey,JSON.stringify(favorites))}catch(e){set("notice","Export decisions to retain favorites.")}
}
function favoriteControls(){
 try{favorites=checkedFavorites(JSON.parse(localStorage.getItem(favKey)||"[]"))}catch(e){set("notice","Could not restore favorites.")}
 $("favorites").onclick=()=>{$("favPanel").open=!$("favPanel").open;favoriteList()};
 $("heart").onclick=()=>{
  if(!ready||!original)return;
  const r={...favNow(),sha256:original.sha256,source:original.clip};
  try{checkedFavorites([r])}catch(e){set("notice",e.message);return}
  const i=favorites.findIndex(v=>favId(v)===favId(r));
  if(i<0)favorites.push(r);else favorites.splice(i,1);
  saveFavorites();
 };
 $("edit").onchange=()=>{$("middle").value="full";show()};
 favoriteList();
}
// The preview stores final skinning transforms in X-lateral viewer space.
// Conjugate rotations and reflect offsets. Anchor each leg at its unedited hip.
function mirrorMap(body){
 const names=body.header.bones;
 return names.map((name,i)=>{
  const other=name.replace(/_([LR])_/g,(_,s)=>s==="L"?"_R_":"_L_")
   .replace(/(hip[FR])([LR])_/,(_,p,s)=>p+(s==="L"?"R":"L")+"_");
  const pair=other===name?name.replace(/^[lr]/,s=>s==="l"?"r":"l"):other;
  const j=names.indexOf(pair);
  return j<0?i:j;
 });
}
function hipRoots(body){
 return body.header.bones.map((_,i)=>{
  let p=i;
  for(let n=0;p>=0&&n<body.header.bones.length;n++){
   if(/^(?:[lr]femurYZ|hip_[LR]_g)$/i.test(body.header.bones[p]))return p;
   p=body.header.parents[p];
  }
  return -1;
 });
}
function reflectPose(body,clip,edit){
 if(edit==="none")return;
 const full=edit==="full",pair=mirrorMap(body),roots=hipRoots(body),j=body.joints;
 const width=pair.length,src=clip.matrices,dst=src.slice();
 if(!full&&!roots.some((p,i)=>p>=0&&pair[i]!==i))throw Error("No left/right leg pairs on this rig. Choose a different edit.");
 for(let f=0;f<clip.header.frames;f++){
  const base=f*width*12,correction=new Map();
  for(let i=0;i<width;i++){
   const h=roots[i];
   if(!full&&h<0)continue;
   if(!full&&!correction.has(h)){
    const delta=[];
    for(let row=0;row<3;row++){
     const a=base+12*h+4*row,b=base+12*pair[h]+4*row,sign=row===0?-1:1;
     let value=src[a+3]-sign*src[b+3];
     for(let k=0;k<3;k++)value+=src[a+k]*j[h*3+k]-sign*src[b+k]*j[pair[h]*3+k];
     delta.push(value);
    }
    correction.set(h,delta);
   }
   for(let row=0;row<3;row++){
    const a=base+12*i+4*row,b=base+12*pair[i]+4*row,sign=row===0?-1:1;
    let offset=sign*src[b+3]+(full?0:correction.get(h)[row]);
    for(let k=0;k<3;k++){
     dst[a+k]=sign*src[b+k]*(k===0?-1:1);
     if(j&&pair[i]!==i)offset+=sign*src[b+k]*j[pair[i]*3+k]-dst[a+k]*j[i*3+k];
    }
    dst[a+3]=offset;
   }
  }
 }
 clip.matrices=dst;
 if(full)for(const [key,data] of Object.entries(clip)){
  if(!/^(blade\d+|weapon|emitter|offhand|way)$/.test(key))continue;
  for(let i=0;i<data.length;i+=12)for(const n of [1,2,3,4,8])data[i+n]*=-1;
 }
}
// Full-length auditions. Never stored in the user's decisions until picked.
const choreography = [["Medium","STAND2","obi_nav_stalk_idle","Ready guard","Start with Obi-Wan’s watchful guard. Look for an easy step into either diagonal without a windup."],
 ["Medium","STAND2","anakin_nav_idle_combat","Pressure guard","Compare a more aggressive starting posture for the same yellow slot. Choose one guard."],
 ["Medium","A2_T__B_","anakin_atk_so","Driving overhead","The downward line gives the exchange a clear accent. Keep the whole recovery."],
 ["Medium","A2_BL_TR","anakin_atk_sfo","Rising opener","Use the rising slice to take the initiative, then watch where the blade settles."],
 ["Medium","A2_BR_TL","obi_atk_fe","Rising answer","A counter from below suits a measured exchange better than a second power stroke."],
 ["Medium","A2_TR_BL","anakin_atk_sfl","Diagonal riposte","A crisp change of line after the rising opener. Check whether it returns cleanly to the selected guard."],
 ["Medium","A2__R__L","obi_atk_so","Level sweep","A broad sweep for changing sides without stopping the duel."],
 ["Medium","A2_SPECIAL","SFO_Right_Slice > SFL_Vertical_Chop > SSE2_Double_Windmill","Pressure sequence","The sustained turning finish fits the Mustafar rhythm. Keep this multi-hit phrase in the kata slot."],
 ["Medium","A2_SPECIAL","SFO_Low_Right_Glide > SFL_Low_Left_Glide > SFE_360_SpinChop","Counter sequence","Compare the alternating lines and final turning cut against the more aggressive kata."],
 ["Fast","SABERFAST_STANCE","dooku_nav_idle","Fencing guard","Try a poised start that leaves room for a sudden blade change."],
 ["Fast","A1__R__L","dooku_atk_sfo","High swipe","A direct horizontal interruption inspired by the close exchanges aboard the Invisible Hand."],
 ["Fast","A1_BL_TR","obi_atk_fl","Quick rising cut","An economical lift for a quick answer out of guard."],
 ["Fast","A1_TL_BR","obi_atk_sfo","Quick diagonal","A descending glide from the opposite side. Check recovery before chaining."],
 ["Fast","A1_SPECIAL","SFO_High_Right_Swipe > SFL_Mid_Left_Swipe > SFE_Lunge","Fencing sequence","Two changes of line and a thrust give this kata a distinct finish. Also shared by Tavion."],
 ["Strong","SABERSLOW_STANCE","mace_nav_altidle","Composed guard","Let the stillness before the attack carry the weight. Inspect the corrected shoulders."],
 ["Strong","A3_T__B_","mace_atk_sso","Committed overhead","The deliberate downward finish suits a decisive single blow."],
 ["Strong","A3_T__B_","anakin_atk_so","Overhead alternative","Try the same attack proposed for Medium here if yellow should stay more defensive."],
 ["Strong","A3_TR_BL","mace_atk_so","Power diagonal","A decisive descending diagonal with a strong finish, inspired by the office duel."],
 ["Strong","A3_TL_BR","anakin_atk_sl2","Reverse diagonal","The longer opposite cut gives the style a second line of pressure."],
 ["Strong","A3__L__R","mace_atk_sfl","Level power cut","A level path that reads clearly beside the two diagonals."],
 ["Strong","A3_SPECIAL","Mace_Atk_FO > Mace_Atk_FL > Mace_Atk_FE","Three-cut finish","Use the complete progression for a committed finish. This slot also affects Desann."],
 ["Desann","SABERDESANN_STANCE","vader_nav_stalk_idle","Heavy guard","Vader is a secondary reference for controlled weight. Check reach on the larger Desann body."],
 ["Desann","A4_T__B_","vader_atk_se","Vertical punishment","A nearly vertical finish distinguishes this heavy cut from the sweeping attacks."],
 ["Desann","A4_TR_BL","vader_atk_so","Heavy diagonal","Use the descending arc for deliberate forward pressure."],
 ["Desann","A4__L__R","anakin_atk_fe","Broad lateral strike","A wider, more mobile alternative to the planted heavy attacks."],
 ["Tavion","SABERTAVION_STANCE","dooku_nav_altidle","Invitation guard","A fencing posture invites a counter. Check the silhouette on Tavion’s own model."],
 ["Tavion","A5_BL_TR","dooku_atk_fo","Underhand reply","Use an underhand line for an angled answer after a parry."],
 ["Tavion","A5_BR_TL","mace_atk_sfo","Reverse lift","A quick lift in the opposite direction. Borrow the blade line without importing the heavier guard."],
 ["Tavion","A5__L__R","dooku_atk_fl","Fencing cut","A flat change of side fits a mobile duelist."],
 ["Tavion","A5_TR_BL","obi_atk_ssl2","Angled finish","Try the downward finish after the lighter fencing cuts."],
 ["Dual","SABERDUAL_STANCE","serra_nav_stalk_idle","Paired guard","Keep both hands independently armed. Check separation from the hips."],
 ["Dual","A6__L__R","serra_atk_sso","Paired sweep","Both blades sweep across on similar lines. Watch the second blade through recovery."],
 ["Dual","A6__L__R","serra_atk_sse","Paired follow-through","A longer alternative with a slight downward bias on both blades. Choose one paired sweep."],
 ["Dual","P6_S6_T_","serra_block1_hi","High paired block","Compare the two weapon positions at contact and on exit."],
 ["Fast","P1_S1_TR","obi_block1_r","Shared right guard","Test the high right line from Obi-Wan’s defensive vocabulary. This one JA slot affects all five single styles."],
 ["Medium","P1_S1_T_","mace_block1_hi","Shared overhead guard","A compact answer to a heavy downward strike. Check all five single styles before approving."],
 ["Tavion","P1_S1_BL","dooku_altblock1_lowl","Shared low guard","Try the low outside line as a fencing response. This slot is shared across single styles."],
 ["Staff","WALK_STAFF","obi_nav_walk","Footwork study only","Compare step cadence only. Retain the JA staff grip and both blade ends."],
 ["Staff","RUN_STAFF","mace_nav_run","Footwork study only","Compare forward drive only. A single-hilt run cannot replace a staff grip directly."]];
const auditions=[];
function buildAuditions(){
 const menu=$("audition"),groups=new Map();
 for(const [style,id,name,title,why] of choreography){
  const slot=slotMap.get("BOTH_"+id);
  const matches=[...sourceMap.values()].filter(c=>c.clip===name&&c.mapped&&!c.cloakOnly);
  if(!slot?.styles.includes(style)||matches.length!==1)continue;
  const clip=matches[0];
  if(!groups.has(style)){
   const group=document.createElement("optgroup");group.label=style;
   groups.set(style,group);menu.append(group);
  }
  const i=auditions.length;
  auditions.push({style,slot,clip,why});
  const label=style+" · "+title+" · "+clip.performer+" · "+format(clip.seconds);
  groups.get(style).append(new Option(label,String(i)));
 }
 $("auditionBar").hidden=!auditions.length;
 menu.options[0].textContent="Choreography review · "+auditions.length+" comparisons";
 menu.onchange=()=>{if(menu.value!=="")audition(Number(menu.value));else set("pitch","")};
 $("prevAudition").onclick=()=>stepAudition(-1);
 $("nextAudition").onclick=()=>stepAudition(1);
}
function stepAudition(dir){
 const v=$("audition").value;
 audition(v===""?(dir===1?0:auditions.length-1):(Number(v)+dir+auditions.length)%auditions.length);
}
function audition(i){
 const item=auditions[i];
 if(!item)return;
 const {style,slot,clip}=item;
 $("audition").value=String(i);
 $("style").value=style;$("group").value=slot.groups[0];
 $("find").value=$("query").value=$("owner").value="";
 $("pin").checked=false;$("everyone").checked=true;
 $("sourceType").value=clip.moves?comboGroup:clip.groups[0];
 $("duo").dataset.duo="0";$("middle").value="full";
 $("slow").value="1";for(const p of panes)p.mult.value="1";
 targets(slot.name,item);
}
function auditionNote(){
 const menu=$("audition"),item=auditions[menu.value];
 if(item&&item.slot===selected&&item.clip===original&&$("middle").value==="full"&&$("edit").value==="none"){
  set("pitch",(Number(menu.value)+1)+" / "+auditions.length+" · "+item.why);
 }else{
  menu.value="";set("pitch","");
 }
}
function start(){
 db.sets.push("nicjk_humanoid");
 initPanes();
 indexLibrary();
 for(const c of sourceMap.values()){
  c.category=motionCategory(c);
  c.search+=" "+c.groups.join(" ").toLowerCase();
 }
 favoriteControls();buildAuditions();
 $("suggest").onclick=()=>{$("middle").value="full";preferSource();show()};
 set("totals",bodyClips.length+" clips · "+recordings.length+" replays · "+db.slots.length+" JA slots");
 options("set",db.sets.map(s=>{const key=s.replace(/^rots_humanoid_/,"");return [s,s==="nicjk_humanoid"?"NicJK · Custom humanoid":(cast[aliases[key]||key]||key)+(key.endsWith("_people")?" (Human rig)":"")+" · "+s]}));
 options("style",["Medium","Tavion","Fast","Strong","Desann","Dual","Staff","All"].map(s=>[s,s==="All"?"All JA slots":s]));
 options("group",[["","All actions"],...db.groups.map(n=>[n,n])],"Directional cuts");
 refreshActions();
 options("body",["kyle","jedi","luke","tavion","desann","reborn"].map(s=>[s,"JA · "+s]));
 options("owner",[["","All folders"],...[...new Set([...sourceMap.values()].map(s=>s.folder))].sort().map(s=>[s,s])]);
 try{const local=localStorage.getItem(storage);if(local)decisions=validate({version:1,library:db.digest,picks:JSON.parse(local)})}catch(e){set("notice","Storage unavailable. Please export your decisions.")}
 populateSources();shelf();targets("BOTH_A2_T__B_");
 $("group").onchange=()=>{$("find").value="";targets()};
 $("related").onclick=related;
 $("pin").onchange=()=>{if(!$("pin").checked)goSlot()};
 $("style").onchange=()=>{$("find").value="";targets()};$("find").oninput=()=>targets($("slot").value);
 $("slot").onchange=()=>goSlot();
 $("set").onchange=()=>{
  const custom=$("set").value==="nicjk_humanoid";
  if(custom||$("everyone").disabled)$("everyone").checked=custom;
  $("everyone").disabled=custom;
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
 $("sourceType").onchange=()=>{$("middle").value="full";$("owner").value=$("query").value="";populateSources();show()};
 $("convertedOnly").onchange=$("owner").onchange=$("query").oninput=()=>{populateSources($("source").value);show()};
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
  const a=document.createElement("a"),file={version:1,library:db.digest,stage:"proposals",picks:decisions,favorites};
  validate(file);a.href=URL.createObjectURL(new Blob([JSON.stringify(file,null,2)],{type:"application/json"}));
  a.download="JA_AnimForge-picks.json";a.click();setTimeout(()=>URL.revokeObjectURL(a.href),3000);
 };
 $("load").onclick=()=>$("file").click();
 $("file").onchange=async()=>{
  try{
   if(!$("file").files[0])return;
   const file=JSON.parse(await $("file").files[0].text());
   const picks=validate(file),added=checkedFavorites(file.favorites||[]);
   if(Object.keys(picks).some(k=>decisions[k])&&!confirm("Replace overlapping picks from this file?"))return;
   favorites=[...new Map([...favorites,...added].map(r=>[favId(r),r])).values()];saveFavorites();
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
