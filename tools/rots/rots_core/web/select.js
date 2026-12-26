const ui = id => document.getElementById(id);
const db = JSON.parse(ui("data").textContent), book = db.catalog, slots = book.slots;
const sessionKey = "nicjk.select." + book.catalogId;
const one = (tag, text, cls="") => {
  const x = document.createElement(tag); x.textContent = text; x.className = cls; return x;
};
const set = (id, text) => { ui(id).textContent = text; };
const fail = e => { set("problem", e.message || String(e)); set("loading", ""); };
window.addEventListener("unhandledrejection", e=>fail(e.reason));
const decimal = x => (+x).toFixed(1), pad = x => String(x).padStart(2, "0");
const action = (text, run, cls="") => {
  const b = one("button", text, cls); b.type="button"; b.onclick=run; return b;
};
const entry = () => ({action:"pending", selection:null, rejected:[], note:""});
let answers = {schema:book.schema, catalogId:book.catalogId, decisions:Object.fromEntries(slots.map(s=>[s.id,entry()]))};
function validate(d){
  if (d.schema !== book.schema || d.catalogId !== book.catalogId || !d.decisions ||
      Object.keys(d.decisions).length !== slots.length) throw Error("The decision file belongs to another review.");
  for(const s of slots){
    const row=d.decisions[s.id];
    if(!row || !["keep","pending","select","correct"].includes(row.action) ||
      typeof row.note!=="string" || !Array.isArray(row.rejected) || new Set(row.rejected).size!==row.rejected.length ||
      row.rejected.some(k=>!s.candidates.some(c=>c.id===k)) ||
      (row.action === "select" ? !s.candidates.some(c=>c.id===row.selection && c.eligible && !row.rejected.includes(c.id)) : row.selection!==null))
      throw Error("Invalid decision for " + s.id);
  }
  return d;
}
try{
  const saved=localStorage.getItem(sessionKey);
  if(saved) answers=validate(JSON.parse(saved));
  set("notice",saved?"Opened your local decisions.":"Choices are saved here. Export a copy to keep.");
}catch(e){set("notice","Local save unavailable. Export your decisions before closing.");}

let index=0, mode="flow", seconds=0, time=0, running=true, prev=0, generation=0, prepared=false;
let subjects=[], schedule=[], views=[], model=null;
const panel = ()=>slots[index], current = ()=>answers.decisions[panel().id];
const size = o=>Object.values(o).filter(x=>x.action==="keep"||x.action==="select").length;
function storeChoices(){
  try{localStorage.setItem(sessionKey,JSON.stringify(answers));set("notice","Saved in this browser. Export a copy to keep.");}
  catch(e){set("notice","Use Export decisions before closing this page.");}
}
function tabs(){
  const p=panel(), list=ui("styles");
  list.replaceChildren();
  for(const style of [...new Set(slots.map(x=>x.style))]){
    const members=slots.filter(s=>s.style===style), b=action(members[0].name,()=>show(slots.findIndex(x=>x.style===style)));
    b.append(one("b",members.filter(s=>["keep","select"].includes(answers.decisions[s.id].action)).length+"/"+members.length));
    b.dataset.on=String(style===p.style); list.append(b);
  }
  const opts=ui("slot");opts.replaceChildren();
  slots.forEach((s,i)=>{
    if(s.style!==p.style)return;
    const mark={pending:"○",keep:"✓",select:"✓",correct:"↺"}[answers.decisions[s.id].action];
    const option=one("option",mark+"  "+s.id+"   ·   "+s.direction);
    option.value=i;option.selected=i===index;opts.append(option);
  });
  set("counts", size(answers.decisions)+" of "+slots.length+" decided");
}
function decide(kind, identity=null){
  const d=current(); d.selection=identity;d.action=kind;
  if(identity)d.rejected=d.rejected.filter(k=>k!==identity);
  storeChoices();choices();
}
function reject(id){
  const d=current();
  if(d.rejected.includes(id)) d.rejected=d.rejected.filter(k=>k!==id);
  else d.rejected.push(id);
  if(d.selection===id){d.selection=null;d.action="pending";}
  storeChoices();choices();
}
function choices(){
  tabs();
  const d=current(), p=panel(), c=p.candidates.find(x=>x.id===d.selection);
  const title={keep:"Keep vanilla JA",pending:"Awaiting your decision",correct:"Correction requested",select:"Selected "+(c?.source||"")};
  set("decision",title[d.action]+(d.rejected.length ? "   ·   "+d.rejected.length+" rejected":""));
  ui("revise").dataset.on=String(d.action==="correct");
  ui("note").value=d.note;
  subjects.forEach(({candidate,kind,card,buttons})=>{
    const yes=(kind==="stock" && d.action==="keep")||(candidate&&candidate.id===d.selection);
    card.classList.toggle("selected",!!yes);
    buttons.replaceChildren();
    if(kind==="stock")buttons.append(action(yes?"✓ Keeping JA":"Keep JA",()=>decide("keep"),yes?"chosen":""));
    if(kind==="current")buttons.append(one("small","Comparison only"));
    if(candidate){
      const bad=d.rejected.includes(candidate.id);
      if(candidate.eligible)buttons.append(action(yes?"✓ Selected":"Select",()=>decide("select",candidate.id),yes?"chosen":""));
      else buttons.append(one("small",(candidate.mesh?.body||Object.keys(candidate.mesh?.hits||{}).length)?"Study only · saber crosses body":"Study only · needs work"));
      buttons.append(action(bad?"Undo rejection":"Reject",()=>reject(candidate.id),bad?"rejected":""));
    }
  });
}
function pane(slot, i, candidate){
  const kind=i===0?"stock":i===1?"current":"candidate";
  const card=one("article","","card"+(i===2?" focus":"")), title=one("div","","cap");
  const label=i===0?"01   /   Vanilla JA":i===1?"02   /   Existing pack":i===2?"03   /   New study":"04   /   Alternative";
  const main=i===0?"Jedi Academy":i===1?slot.current.character:candidate.character;
  title.append(one("div",label,"kicker"),one("h3",main),one("code",i===0?slot.id:i===1?slot.current.source:candidate.source));
  const box=one("div","","canvasbox"), phase=one("span","","phase"), canvas=views[i].canvas;
  box.append(canvas,phase);
  const caption=one("div","","caption"),buttons=one("div","","action");
  const baseMs=slot.times[slot.id];
  caption.append(one("strong",candidate?"Ticks "+candidate.first+"–"+candidate.last+"   ·   "+baseMs+" ms":
    i===0?slot.stock[1]+" frames   ·   "+baseMs+" ms":slot.current.frameCount+" frames   ·   JA clock"));
  caption.append(one("div",candidate?decimal(candidate.blade?.degrees_off??candidate.measurements.direction_error)+"° from JA  ·  "+decimal(candidate.blade?.tip_rms??candidate.measurements.tip_rms)+" u tip RMS":
    i===0?"Reference path and timing":slot.current.directory,"small"));
  const readout=one("div","","measured");readout.hidden=true;
  const sample=one("div","","measured sample");sample.hidden=true;
  caption.append(readout,sample,buttons);card.append(title,box,caption);
  ui("cards").append(card);
  return {candidate,kind,card,buttons,phase,readout,sample};
}
function encounterTable(p,tests){
  const section=ui("receipts");
  const fresh=tests.some(test=>"beforeReady" in test.paths.ja);
  section.hidden=!fresh;
  section.replaceChildren();
  if(!fresh)return;
  const columns=[{key:"ja",label:"Vanilla JA"}];
  p.candidates.forEach((take,i)=>{
    if(tests.some(t=>t.paths[take.packedSha256])){
      columns.push({key:take.packedSha256,label:(i===0?"03":"04")+" · "+take.character,source:take.source});
    }
  });
  const title=one("summary","");
  const viewport=one("div","","scroller"), table=one("table",""),head=table.createTHead().insertRow();
  table.setAttribute("aria-label","Health damage and timing by server setup");
  head.append(one("th","Target setup"));
  for(const item of columns){
    const cell=one("th",item.label);
    if(item.source)cell.append(one("code",item.source));
    head.append(cell);
  }
  let changed=0,comparable=0;
  const body=table.createTBody();
  for(const [j,test] of tests.entries()){
    const row=body.insertRow(),control=test.paths.ja;
    const label=ui("encounter").options[j].textContent;
    const button=action(label,()=>{
      if(!prepared)return;
      ui("encounter").value=String(j);
      ui("recording").checked=true;
      serverPaths(p);
      const active=schedule.find(x=>x.key===p.id);
      if(active){
        const at=control.beforeReady?control.first-control.fired:null;
        const ms=at??Math.round(p.times[p.id]*.5);
        const point=control.points.reduce((best,r)=>Math.abs(r[0]-ms)<Math.abs(best[0]-ms)?r:best);
        pause(true);time=active.start+point[0]/1000;
      }
      fitCamera();render();
      ui("measured").scrollIntoView({block:"start"});
    });
    row.insertCell().append(button);
    let flag=false,matched=false;
    for(const {key} of columns){
      const cell=row.insertCell(), path=test.paths[key];
      if(!path){
        cell.append(one("span","Unavailable","muted"));
        continue;
      }
      if(key!=="ja"){
        matched ||= path.beforeReady!=null&&control.beforeReady!=null;
        if((path.beforeReady>0)!==(control.beforeReady>0)&&path.beforeReady!=null&&control.beforeReady!=null){
          flag=true;
          cell.className="changed";
          cell.append(one("b",path.beforeReady?"Added damage":"Lost damage"));
        }
      }
      if(path.beforeReady==null){
        cell.append(one("span","Recovery unverified","muted"));
      }else{
        cell.append(one("span",path.beforeReady?path.beforeReady+" damage · "+path.first+" ms":"No damage"));
        if(path.afterReady)cell.append(one("span","+"+path.afterReady+" after ready","muted"));
        if(path.beforeReady&&path.firstMove)cell.append(one("code",path.firstMove));
      }
    }
    comparable+=Number(matched);
    changed+=Number(flag);
  }
  title.textContent="Server damage by target · "+comparable+(comparable===1?" matched setup":" matched setups")+" · "+changed+" with a different outcome";
  viewport.append(table);
  section.append(title,one("p","Choose a target to pause on the closest complete JA blade sample to first damage, or at mid-cut for a miss. Times start at attack input. Each cell covers one test up to the first ready command. A changed outcome means damage in one version and none in the other. The move is the server state when damage was recorded. Late damage appears separately."),viewport);
}
function serverPaths(p,initial=false){
  const cases=db.serverTraces?.[p.id]||[], select=ui("encounter");
  if(initial){
    select.replaceChildren();
    for(const [j,test] of cases.entries()){
      const side=test.left===0?"center":Math.abs(test.left)+" "+(test.left>0?"left":"right");
      const defense=["unguarded","auto defense","block input","counterattack"][test.guard];
      const option=one("option","Test "+test.trial+" · "+test.forward+" forward · "+side+(defense?" · "+defense:""));
      option.value=String(j);select.append(option);
    }
    select.disabled=cases.length<2;
    encounterTable(p,cases);
  }
  const test=cases[Number(select.value)||0];
  ui("measured").hidden=!test;
  const enabled=!!test&&ui("recording").checked;
  [...ui("receipts").querySelectorAll("button")].forEach((el,i)=>
    el.setAttribute("aria-pressed",String(enabled&&i===select.selectedIndex)));
  select.hidden=!enabled;
  ui("traceInfo").hidden=!enabled;
  for(const s of subjects){
    const target=s.kind==="stock"?"ja":s.candidate?.packedSha256;
    s.recorded=enabled&&target?test.paths[target]:null;
    s.readout.hidden=!enabled;
    s.sample.hidden=!s.recorded;
    s.readout.className="measured"+(s.recorded?"":" absent");
    if(s.recorded){
      const r=s.recorded;
      const damage=r.beforeReady??r.damage;
      const label=!damage?"No damage":damage+" damage · first at "+r.first+" ms";
      const late=r.afterReady?" · +"+r.afterReady+" after ready":"";
      s.readout.textContent=label+late+" · "+r.points.length+" blade samples";
    }else s.readout.textContent="No matching server capture";
    if(s.bounds){
      s.bounds=s.clipBounds.slice();
      for(const row of s.recorded?.points||[])s.bounds.push(row[1],row[2]);
    }
  }
  const control=test?.paths.ja;
  const contact=control?.first==null?null:control.first-control.fired;
  ui("seekHit").hidden=!enabled||contact==null||contact<0||contact>p.times[p.id];
  ui("seekHit").onclick=()=>{
    if(!prepared||contact==null)return;
    const active=schedule.find(x=>x.key===p.id);
    pause(true);time=active.start+contact/1000;render();
  };
}

function route(p){
  if(mode==="combo" && ui("follow").value && p.plan.choices)return p.plan.choices[ui("follow").value];
  return p.plan[mode];
}
function followOptions(p){
  const list=ui("follow"), previous=list.value;
  const show=mode==="combo"&&!!p.plan.choices;
  ui("followLabel").hidden=!show;
  if(!show)return;
  list.replaceChildren(new Option("Suggested pair",""));
  for(const s of slots.filter(x=>x.style===p.style)){
    const suffix=s.id.slice(-5);
    const gated=p.plan.choices[suffix].length===p.plan.flow.length;
    list.append(new Option(suffix+" · "+s.direction+(gated?" · returns to ready":""),suffix));
  }
  if(p.plan.choices[previous])list.value=previous;
}
function scriptTiming(p){
  const summary=one("details","","probe");
  summary.append(one("summary","Source motion and native attack timing"));
  summary.append(one("p","A neutral script run shows how the native game logic uses each passage. The figures come from the compiled ROTS interpreter with no target. A blade window enables contact tests. A hit still requires contact with an opponent. JA uses its own damage rules and footwork throughout."));
  for(const c of p.candidates){
    const v=db.nativeProfiles[c.id];
    const title=one("h4",c.source+"   ·   "+c.first+"–"+c.last+"   →   "+c.targetMs+" ms in JA");
    summary.append(title);
    summary.append(one("p","The source advances between "+Math.round(v.minStep*100)+"% and "+Math.round(v.maxStep*100)+"% of a constant trim per JA key. The adjustment follows the blade path."));
    if(!v.scripts.length){
      summary.append(one("p","No matching neutral entry. See the source references below."));
      continue;
    }
    const group=new Map();
    for(const {actor,...r} of v.scripts){
      const k=JSON.stringify(r);
      if(!group.has(k))group.set(k,{...r,actors:[]});
      group.get(k).actors.push(actor);
    }
    for(const a of group.values()){
      const who=a.actors.length>3 ? a.actors.slice(0,2).join(", ")+" and "+(a.actors.length-2)+" more" : a.actors.join(", ");
      const windows=a.windows.map(([i,j])=>i+"–"+j).join(", ");
      const label=one("p",who+" · "+a.sequence,"mono");label.title=a.actors.join(", ");summary.append(label);
      const full=a.duration!=null?decimal(a.duration)+" ms until the next action":"Still running at the observation limit";
      const flags=a.windows.length?"Blade active on native simulation ticks "+windows+". "+(a.recovery==null?"":decimal(a.recovery)+" ms from the last active interval to exit."):"No active blade interval in this run.";
      summary.append(one("p",full+" · "+decimal(a.travel)+" u travel. "+flags));
      const match=a.samples?a.active+" of "+a.samples+" samples in the selected passage have an active blade. "+a.air+" are airborne.":"This run did not reach the selection.";
      summary.append(one("p",match));
    }
  }
  return summary;
}
function explain(p){
  const facts=ui("facts");facts.replaceChildren();
  const path=one("p");path.append(one("code",route(p).join("  →  ")));facts.append(path);
  const stop=mode==="combo"&&ui("follow").value&&route(p).length===p.plan.flow.length;
  if(stop){
    const degrees=p.plan.angles[ui("follow").value];
    facts.append(one("p","Strong returns to ready for this "+degrees+"° request. JA allows a second cut at 135° to 215° on an uninterrupted first swing."));
  }
  if(mode==="combo"&&!stop&&ui("partner").checked&&p.candidates.length){
    const paired=route(p).find(key=>key!==p.id&&answers.decisions[key]?.action==="select");
    const chosen=paired&&slots.find(s=>s.id===paired).candidates.find(c=>c.id===answers.decisions[paired].selection);
    facts.append(one("p",chosen?"Candidate panes also use your selection for "+paired+" ("+chosen.source+").":"Other strokes in this chain use vanilla JA."));
  }
  const table=one("table"),scroll=one("div","","scroller");
  function row(title, values, th=false){
    const tr=one("tr");tr.append(one(th?"th":"td",title));
    for(const text of values)tr.append(one(th?"th":"td",text));
    table.append(tr);
  }
  const ms=p.times[p.id], ref=p.current, measurements=p.candidates.map(c=>c.measurements);
  const old=ref.clipStart==null?"Full clip":ref.clipStart+"–"+ref.clipEnd;
  const span=s=>s[0]+"–"+(s[0]+s[1]-1)+" at "+s[3]+" fps";
  row(p.code,["Vanilla JA","Existing "+ref.library,...p.candidates.map(c=>c.character)],true);
  row("Animation",[p.id,ref.source,...p.candidates.map(c=>c.source)]);
  row("Review",["Keep available","Reference only",...p.candidates.map(c=>c.role)]);
  row("Source span",[span(p.stock),span(ref.span),...p.candidates.map(c=>"Ticks "+c.first+"–"+c.last+" of "+decimal(c.fullMs)+" ms")]);
  row("Source passage",["JA target",old,...p.candidates.map(c=>decimal(c.sourceMs)+" ms   ·   "+c.rate+"×")]);
  const nominal=spec=>decimal(spec[1]*1000/Math.abs(spec[3]))+" ms";
  row("Nominal clip", [nominal(p.stock),nominal(ref.span),...p.candidates.map(c=>nominal(p.stock))]);
  row("Attack timer",[ms+" ms",ms+" ms on JA",...p.candidates.map(c=>c.targetMs+" ms")]);
  const flow=p.plan.flow.map(s=>p.times[s]);
  const schedule=flow.slice(1,-1).join(" / ")+" ms";
  row("Start / cut / return",[schedule,schedule,...p.candidates.map(()=>schedule)]);
  row("Entry / exit tip offset",["0 / 0 u","Existing blend",...measurements.map(q=>q.shift_entry+" / "+q.shift_exit+" u")]);
  if(ref.blade && p.candidates.every(c=>c.blade)){
    const paths=[ref.blade,...p.candidates.map(c=>c.blade)];
    row("Tip path RMS",["0 u",...paths.map(q=>decimal(q.tip_rms)+" u")]);
    row("Direction error",["0°",...paths.map(q=>decimal(q.degrees_off)+"°")]);
    row("Blade axis RMS",["0°",...paths.map(q=>decimal(q.orientation_deg)+"°")]);
    row("Forward reach",[decimal(ref.blade.reach_ja)+" u",...paths.map(q=>decimal(q.reach_new)+" u")]);
    row("Forward difference, min / max",["0 / 0 u",...paths.map(q=>decimal(q.front_min_lead)+" / "+decimal(q.front_max_lead)+" u")]);
    if(paths.every(q=>Number.isFinite(q.first_three_step_error))){
      const percent=x=>Math.round(x*100)+"%";
      row("First / last 3 steps · largest tip difference vs JA peak speed",["0% / 0%",...paths.map(q=>percent(q.first_three_step_error)+" / "+percent(q.last_three_step_error))]);
      row("Largest change in step vs JA peak speed",["0%",...paths.map(q=>percent(q.key_change_error)+" at key "+(q.key_change_frame+1))]);
    }
    row("Peak reach in stroke",[Math.round(ref.blade.peak_phase_ja*100)+"%",...paths.map(q=>Math.round(q.peak_phase_new*100)+"%")]);
  }else{
    row("Tip path RMS",["0 u","Comparison only",...measurements.map(q=>decimal(q.tip_rms)+" u")]);
    row("Direction error",["0°","Comparison only",...measurements.map(q=>decimal(q.direction_error)+"°")]);
  }
  if(ref.blade?.key_peak_ja && p.candidates.every(c=>c.blade?.key_peak_tip)){
    row("Largest tip step on JA key grid",[decimal(ref.blade.key_peak_ja)+" u",...[ref,...p.candidates].map(c=>decimal(c.blade.key_peak_tip)+" u")]);
  }else{
    row("Largest hand-tag step at 40 u",[measurements.length?decimal(measurements[0].stock_largest_step)+" u":"JA","Comparison only",...measurements.map(q=>decimal(q.largest_step)+" u")]);
  }
  row("Palm offset, max",["JA grip","Existing grip",...measurements.map(q=>q.hand_error.toFixed(2)+" u")]);
  if(p.candidates.every(c=>c.sampling)){
    row("Arm length drift between keys",["JA mix","Joint mix",...p.candidates.map(c=>c.sampling.matrix_arm.toFixed(2)+" → "+c.sampling.joint_arm.toFixed(2)+" u")]);
  }
  if(p.joint){
    const comparisons=[p,ref,...p.candidates].map(q=>q.joint);
    const degrees=k=>comparisons.map(j=>decimal(j[k])+"°");
    row("Smallest elbow bend, right / left",comparisons.map(j=>decimal(j.right_elbow_min_deg)+"° / "+decimal(j.left_elbow_min_deg)+"°"));
    row("Torso rotation, max",degrees("spine_turn_deg"));
    row("Torso outside JA poses",degrees("spine_off_deg"));
    row("Right wrist outside JA poses",degrees("right_wrist_off_deg"));
    row("Left wrist outside JA poses",degrees("left_wrist_off_deg"));
    if(comparisons.every(q=>Number.isFinite(q.palm_axis_off_deg))){
      row("Hilt angle in palm · outside JA poses",degrees("palm_axis_off_deg"));
      row("Grip on primary hand",["Reference","Original export",...p.candidates.map(c=>c.stock_grip?"Follow JA grip":"Blend with source")]);
    }
    row("Entry / exit step difference",comparisons.map(j=>decimal(j.entry_step_delta)+" / "+decimal(j.exit_step_delta)+" u"));
    row("Entry / exit tip direction change",comparisons.map(j=>decimal(j.entry_step_turn_deg)+"° / "+decimal(j.exit_step_turn_deg)+"°"));
    row("JA line / wrist guidance",["Reference","Original export",...p.candidates.map(c=>(c.guide||[0,0]).map(v=>Math.round(100*v)+"%").join(" / "))]);
    row("Reach guidance at full projection",["Reference","Original export",...p.candidates.map(c=>Math.round(100*(c.forward||0))+"%")]);
    row("Original keys at each end",["All","Original export",...p.candidates.map(c=>c.anchor?"First two and last two":"First and last")]);
    row("Maximum arm extension",["JA","Original export",...p.candidates.map(c=>c.limit_bend?"Longer of the two source poses":"JA bone lengths")]);
    row("Torso reference",["JA","Original export",...p.candidates.map(c=>c.spine==="stance"?"JA stance":"Source relative to hips")]);
  }
  if(p.mesh){
    const geometry=[p,ref,...p.candidates].map(q=>q.mesh);
    row("Models touched by blade",geometry.map(m=>Object.keys(m.hits).length+" of "+m.models.length));
    row("Blade crossings by model",geometry.map(m=>{
      const hits=Object.entries(m.hits);
      return hits.length?hits.map(([name,hit])=>name+" "+hit.count+"/"+m.samples).join(" · "):"Clear over "+m.samples+" poses";
    }));
    if(geometry.some(m=>m.stock_flap))row("Identical JA garment contact",geometry.map(m=>{
      if(!m.stock_flap)return "—";
      return Object.entries(m.stock_flap).map(([name,ids])=>name+" · same hilt and waist flap at key "+ids.map(k=>k/book.subdivisions+1).join(", ")).join(" / ");
    }));
    if(p.mesh.grip)row("Hilt crossings outside the hands",geometry.map(m=>{
      const hits=Object.entries(m.grip);
      return hits.length?hits.map(([name,hit])=>name+" "+hit.count+"/"+m.samples+" · "+hit.surfaces).join(" / "):"Clear over "+m.samples+" poses";
    }));
  }
  row("Support in source",["JA grip","Existing grip",...p.candidates.map(c=>Math.round(c.supported*100)+"%")]);
  row("Head / chest proximity",["JA pose","Existing pose",...measurements.map(q=>decimal(q.free_head)+" / "+decimal(q.free_chest)+" u")]);
  row("Root and legs",["JA","Original export",...p.candidates.map(c=>"JA · removed "+decimal(c.rootRemoved)+" u of source travel")]);
  scroll.append(table);facts.append(scroll);
  if(db.nativeProfiles && p.candidates.length)facts.append(scriptTiming(p));
  if(p.mesh){
    const m=p.mesh;
    const note=one("details");
    note.append(one("summary","How to read the reach and skin tests"));
    note.append(one("p","The forward difference compares tips at the same instant, when JA reaches over 35% of its maximum projection. A negative value means less reach. The sweep and blade tilt can still change who gets hit."));
    const measured=book.saber?"the 40-unit blade from the single_1 emitter":"the span from 4 to 40 units from the hand";
    note.append(one("p","At each quarter-frame we tested "+measured+" against the posed triangles of "+m.models.join(", ")+". Blade crossings prevent selection. This test omits steering, aim and the blend between attacks."));
    if(m.grip)note.append(one("p","A second check tests the triangles of the hilt against the posed body, omitting the hands. A crossing outside the arms prevents selection. The one exception is a waist flap already touching the hilt at the same stock JA key, with identical body and weapon poses. The table also flags contact with forearms or bracers, which occurs even in some stock cuts. This check covers surface crossings, without classifying flush contact or full enclosure."));
    for(const [i,pane] of [p,ref,...p.candidates].entries()){
      const hits=Object.entries(pane.mesh.hits);
      if(hits.length)note.append(one("p",(i===0?p.id:pane.source)+"  ·  "+hits.map(([name,x])=>name+" ("+x.surfaces+")").join(", ")));
    }
    facts.append(note);
  }

  facts.append(one("p","Nominal duration divides the number of frames by the stated rate. The game uses integer frame intervals, a shorter timer for attacks and a full return. Tip RMS measures path separation in JA units after timing, compression and quarter-frame sampling. Proximity measures the distance from the blade segment to the head and chest joints. It is a screening measurement. Compare the rendered skin as well. Arm length drift is the largest deviation from neighboring key lengths. The two values compare JA matrix and joint interpolation at quarter-frame intervals. Both use identical poses at the authored keys. For each wrist and the torso, the comparison finds the closest joint orientation in all 35 JA cuts and reports the largest gap across this motion. It describes the difference from JA poses, without setting an anatomical limit. Line and wrist guidance show how much the pose solver steers the blade direction and palm targets toward JA. The hand stays within reach. When enabled, the arm extension limit uses the longer shoulder-to-wrist reach of the two input poses at each key. Zero elbow bend is straight. Reach guidance draws the fitted tip toward JA most strongly in front of the player. Entry and exit compare how far and in which direction the tip travels over the first and last frame intervals."));
  if(p.candidates.length){
    const details=one("details");details.append(one("summary","Source references"));
    for(const c of p.candidates){
      details.append(one("p",c.path+"  ·  "+c.sha256,"mono"),one("p",c.sequence||"Clip bound to the source skeleton"));
    }
    facts.append(details);
  }
}
async function sequence(p, subject){
  let offset=0,end=0;
  const segments=[];
  for(const key of route(p)){
    const vote=answers.decisions[key];
    const other=subject.candidate&&mode==="combo"&&ui("partner").checked&&vote?.action==="select";
    const id=subject.candidate&&key===p.id ? subject.candidate.id :
      other?vote.selection:(subject.kind==="current"?p.current.library:"ja")+"/"+key;
    const move=await loadClip(id), start=end;
    end+=p.times[key]/1000;
    const count=move.header.frames;
    const density=/^BOTH_A[12345]_/.test(key)&&count>2?(book.subdivisions||1):1;
    const keys=1+(count-1)/density;
    if(!Number.isInteger(keys))throw Error("Invalid sample count for "+key);
    segments.push({key,move,start,end,offset,count,density,keys});
    offset+=move.header.frames;
  }
  const bones=model.header.bones.length;
  const matrices=new Float32Array(offset*bones*12), weapon=new Float32Array(offset*12);
  for(const s of segments){
    if(book.saber){
      const body=(bones-1)*12;
      if(!s.move.emitter || s.move.matrices.length!==s.count*body ||
        s.move.weapon.length!==12*s.count || s.move.emitter.length!==12*s.count)
        throw Error("Mismatched hilt or blade in "+s.key);
      for(let i=0;i<s.count;i++){
        const at=(s.offset+i)*bones*12;
        matrices.set(s.move.matrices.subarray(i*body,(i+1)*body),at);
        matrices.set(s.move.weapon.subarray(i*12,(i+1)*12),at+body);
      }
      weapon.set(s.move.emitter,s.offset*12);
    }else{
      matrices.set(s.move.matrices,s.offset*bones*12);
      weapon.set(s.move.weapon,s.offset*12);
    }
  }
  const focus=segments.find(x=>x.key===p.id);
  subject.hiltMesh=!!book.saber;
  subject.path=Array.from({length:focus.count},(_,i)=>centre(weapon,focus.offset+i,40));
  subject.segments=segments;subject.focus=focus;
  subject.bounds=[];
  for(let j=0;j<offset;j++)subject.bounds.push(centre(weapon,j,book.saber?-11:-5),centre(weapon,j,40));
  subject.clipBounds=subject.bounds.slice();
  return {header:{frames:offset,seconds:end,arrays:{matrices:{shape:[offset,bones,3,4]}}},matrices,weapon};
}
async function show(next){
  const turn=++generation;prepared=false;
  index=(next+slots.length)%slots.length;
  const p=panel();
  set("problem","");set("code",p.code);
  set("reason",p.reason);set("recommend",p.recommendation);
  followOptions(p);
  ui("partnerLabel").hidden=mode!=="combo";
  ui("cards").replaceChildren();ui("cards").style.setProperty("--cols", String(2+p.candidates.length));
  subjects=[null,null,...p.candidates].map((c,i)=>pane(p,i,c));choices();explain(p);
  const data=await Promise.all(subjects.map(s=>sequence(p,s)));
  if(turn!==generation)return;
  data.forEach((clip,i)=>views[i].setClip(0,clip));
  schedule=subjects[0].segments;seconds=schedule[schedule.length-1].end;
  const focus=schedule.find(x=>x.key===p.id);
  time=focus.start+(focus.end-focus.start)*.45;
  serverPaths(p,true);
  prepared=true;fitCamera();set("loading","");
  if(location.hash!=="#"+p.id){
    try{history.replaceState(null,"","#"+p.id);}catch(e){ /* local file without navigation permission */ }
  }
  render();
}
function render(){
  if(!prepared)return;
  ui("progress").value=time/seconds;
  set("time",Math.round(time*1000)+" / "+Math.round(seconds*1000)+" ms");
  subjects.forEach((s,i)=>views[i].preview(s));
}
function pause(value){running=!value;set("play",running?"Pause":"Play");}
let textures=0;
function tick(now){
  const elapsed=Math.min(.09,(now-prev)/1000);prev=now;
  if(running&&prepared){
    time+=elapsed*Number(ui("speed").value);
    if(time>=seconds){
      if(ui("loop").checked)time%=seconds;
      else{pause(true);time=seconds;}
    }
    render();
  }else if(prepared){
    // A paused frame can acquire textures after its first draw.
    const count=views.reduce((n,v)=>n+v.figures[0].parts.filter(p=>p.picture).length,0);
    if(count!==textures){textures=count;render();}
  }
  requestAnimationFrame(tick);
}
function advance(amount){
  if(!prepared)return;
  const frames=[];
  for(const segment of schedule){
    for(let i=0;i<segment.keys;i++)frames.push(segment.start+(segment.end-segment.start)*i/Math.max(1,segment.keys-1));
  }
  pause(true);
  if(amount>0) time=frames.find(t=>t>time+.00001)??(ui("loop").checked?0:seconds);
  else time=frames.reverse().find(t=>t<time-.00001)??(ui("loop").checked?seconds:0);
  render();
}
function controls(){
  for(const key of ["trail","bones"])ui(key).onchange=render;
  ui("recording").onchange=ui("encounter").onchange=()=>{
    if(prepared){serverPaths(panel());fitCamera();render();}
  };
  new ResizeObserver(()=>{fitCamera();render();}).observe(ui("cards"));
  ui("slot").onchange=e=>show(Number(e.target.value));
  ui("previous").onclick=()=>show(index-1);ui("next").onclick=()=>show(index+1);
  ui("play").onclick=()=>{if(!running&&time>=seconds)time=0;pause(running);};
  ui("progress").oninput=e=>{pause(true);time=Number(e.target.value)*seconds;render();};
  ui("back").onclick=()=>advance(-1);ui("forward").onclick=()=>advance(1);
  ui("clear").onclick=()=>decide("pending");
  ui("follow").onchange=ui("partner").onchange=()=>{if(mode==="combo")show(index);};
  function keepOpen(all){
    const who=all?"all styles":panel().name;
    const pending=slots.filter(s=>(all||s.style===panel().style)&&answers.decisions[s.id].action==="pending");
    if(!pending.length){set("notice","No open slots in "+who+".");return;}
    if(!confirm("Keep vanilla JA for "+pending.length+" undecided slots in "+who+"? This preserves selected takes, rejections, notes and correction requests."))return;
    pending.forEach(s=>answers.decisions[s.id].action="keep");
    storeChoices();choices();
  }
  ui("keepstyle").onclick=()=>keepOpen(false);
  ui("keepall").onclick=()=>keepOpen(true);
  ui("revise").onclick=()=>decide("correct");
  ui("note").oninput=e=>{current().note=e.target.value;storeChoices();};
  document.querySelectorAll("#sequence button").forEach(b=>b.onclick=()=>{
    mode=b.dataset.mode;document.querySelectorAll("#sequence button").forEach(t=>t.dataset.on=String(t===b));
    show(index);
  });
  document.querySelectorAll("#angles button").forEach(b=>b.onclick=()=>{
    camera={turn:Number(b.dataset.turn),lift:.115,far:132,centre:[0,-8,34]};
    document.querySelectorAll("#angles button").forEach(t=>t.dataset.on=String(t===b));fitCamera();render();
  });
  window.addEventListener("keydown",e=>{
    if(/^(INPUT|SELECT|TEXTAREA|BUTTON)$/.test(e.target.tagName)||e.ctrlKey||e.altKey||e.metaKey)return;
    const ctl={Space:"play",ArrowLeft:"back",ArrowRight:"forward"}[e.code];
    if(ctl){e.preventDefault();ui(ctl).click();}
  });
  ui("save").onclick=()=>{
    const blob=new Blob([JSON.stringify(answers,null,2)],{type:"application/json"});
    const link=one("a");link.href=URL.createObjectURL(blob);link.download="NicJK-decisions-"+book.catalogId.slice(0,10)+".json";
    link.click();setTimeout(()=>URL.revokeObjectURL(link.href),3000);
    set("notice","Export requested. Keep the JSON with this review.");
  };
  ui("load").onclick=()=>ui("import").click();
  ui("import").onchange=async e=>{
    const f=e.target.files[0];if(!f)return;
    try{
      const data=validate(JSON.parse(await f.text()));
      if(!confirm("Replace local choices and notes with this decision file?"))return;
      answers=data;storeChoices();await show(index);set("problem","");
    }catch(error){fail(error);}finally{e.target.value="";}
  };
}
function modelPicker(){
  const names=Object.keys(db.bodies||{});
  if(!names.length)return;
  const picker=ui("body"), cache=new Map([["kyle",Promise.resolve(model)]]);
  const bones=JSON.stringify(model.header.bones), parents=JSON.stringify(model.header.parents);
  let request=0, shown="kyle";
  for(const name of ["kyle",...names]){
    const option=one("option",name[0].toUpperCase()+name.slice(1));
    option.value=name;picker.append(option);
  }
  picker.value=shown;
  ui("bodyNote").hidden=ui("bodyLabel").hidden=false;
  picker.onchange=async()=>{
    const name=picker.value, ticket=++request;
    if(name===shown)return;
    try{
      if(!cache.has(name))cache.set(name,unpack(db.bodies[name]));
      const next=await cache.get(name);
      if(ticket!==request)return;
      if(JSON.stringify(next.header.bones)!==bones||JSON.stringify(next.header.parents)!==parents||
        next.header.parts.some(p=>p.texture&&!db.pictures[p.texture]))
        throw Error("The selected model does not match the review rig or textures.");
      for(const v of views){
        const clip=v.figures[0].clip;
        v.setModel(0,next,path=>db.pictures[path]);
        if(clip)v.setClip(0,clip);
      }
      model=next;shown=name;textures=-1;render();
    }catch(error){
      if(ticket!==request)return;
      picker.value=shown;cache.delete(name);fail(error);
    }
  };
}
async function initialize(){
  set("stamp",book.version+"   /   "+book.catalogId.slice(0,12));
  if(!window.DecompressionStream)throw Error("Open this local file in a browser with DecompressionStream and WebGL 2.");
  model=await unpack(db.body);
  for(let i=0;i<4;i++){
    const canvas=one("canvas");canvas.setAttribute("aria-label","Synchronized motion pane "+(i+1));
    const view=new SaberView(canvas);view.setModel(0,model,path=>db.pictures[path]);views.push(view);
  }
  controls();modelPicker();
  await show(Math.max(0,slots.findIndex(s=>"#"+s.id===location.hash)));
  requestAnimationFrame(tick);
}
initialize().catch(fail);
