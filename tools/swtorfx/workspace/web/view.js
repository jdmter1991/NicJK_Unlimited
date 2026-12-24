// Effects in motion: one with its parts, several beside each other with one clock, or what an ability shows in its order.
import { Drawing } from "./draw.js";
import { ask, el, Failed, few, fileName, fill, go, link, plural, problem, query, seconds, where } from "./app.js";
import { PARTS } from "./words.js";

const kept = new Map();                     // the last runs, so that going back and forth asks for nothing
const KEEP = 12;

async function run(key, set) {
  const address = `/api/effect/${key}/scene?` + query(set);
  if (kept.has(address)) { const r = kept.get(address); kept.delete(address); kept.set(address, r); return r; }
  let r;
  try { r = await fetch(address); } catch { throw new Failed("The workspace does not answer. Is it still running?", 0, "offline"); }
  if (!r.ok) { const o = await r.json().catch(() => ({})); throw new Failed(o.error || `The workspace gave no readable answer (${r.status}).`, r.status, o.code); }
  const lines = (await r.text()).trim().split("\n"), head = JSON.parse(lines[0]), end = JSON.parse(lines.at(-1));
  const one = { head, end, lines: lines.slice(1, -1), made: [], at(i) { return this.made[i] ||= JSON.parse(this.lines[i]); } };
  kept.set(address, one);
  if (kept.size > KEEP) kept.delete(kept.keys().next().value);
  return one;
}

const SPEEDS = [0.1, 0.25, 0.5, 1, 2];
const VIEWS = { side: ["From the side", -90, 12], front: ["From ahead", 0, 12], behind: ["From behind", 180, 15], slant: ["At a slant", -145, 20], above: ["From above", -90, 85] };
const BACKS = { dark: ["Dark", [.07, .08, .1]], black: ["Black", [0, 0, 0]], grey: ["Grey", [.3, .32, .35]], light: ["Light", [.75, .77, .8]] };
const POSES = { stand: "stands", left: "left hand out", right: "right hand out", both: "both hands out" };
const FIRST = { seconds: 4, stop: 2, distance: 1, height: 0, pose: "stand", seed: 1, carry: "", params: "" };

// what a page keeps from one effect to the next
const taste = { speed: 1, loop: true, back: "dark", floor: true, people: true, bones: false, view: "side", set: {} };

/* panes: [{title, layers: [{key, name, at, set}]}]. Each layer is a run of one effect that begins `at` seconds after the others.
   options: parts = with the list of the first layer's parts; quiet = the settings of the stage are not offered */
export function player(place, panes, options = {}) {
  const set = { ...FIRST, ...taste.set, ...options.set }, all = panes.flatMap(p => p.layers);
  let t = 0, playing = true, last = 0, whole = 1, step = 1 / 30, solo = new Set(), mute = new Set(), dirty = true, dead = false, turn = 0;
  const pad = [];
  const clock = el("output"), slider = el("input", { type: "range", min: 0, step: "any", value: 0, "aria-label": "Time" }), count = el("p.note"), notes = el("div"), stage = el("div.stage" + (panes.length > 1 ? ".many" : "")), list = el("div");
  const touch = () => { dirty = true; };

  for (const p of panes) {
    const canvas = el("canvas", { tabIndex: 0, "aria-label": "The effect in motion. Drag to turn, right button or Shift to move, wheel to come nearer" });
    const box = el("figure", null, panes.length > 1 || p.title ? el("figcaption", null, p.title) : null, canvas, el("div.badge", { hidden: true }));
    stage.append(box);
    try {
      p.drawing = new Drawing(canvas, () => { touch(); tell(); });
    } catch (e) {
      fill(place, problem(new Failed(e.message, 0, "webgl")));
      return () => { for (const q of panes) q.drawing?.end(); };
    }
    p.box = box;
    pad.push(canvas);
    canvas.addEventListener("pointerdown", e => { canvas.setPointerCapture(e.pointerId); canvas.from = [e.clientX, e.clientY]; canvas.moves = e.button === 2 || e.button === 1 || e.shiftKey; });
    canvas.addEventListener("pointermove", e => {
      if (!canvas.from) return;
      const dx = e.clientX - canvas.from[0], dy = e.clientY - canvas.from[1], c = p.drawing.camera;
      canvas.from = [e.clientX, e.clientY];
      if (canvas.moves) { const a = c.axes(), k = c.far * .93 / canvas.clientHeight; c.at = c.at.map((v, i) => v - a.right[i] * dx * k + a.up[i] * dy * k); } else { c.yaw -= dx * .4; c.pitch = Math.max(-89, Math.min(89, c.pitch + dy * .4)); }
      together(c);
    });
    for (const n of ["pointerup", "pointercancel"]) canvas.addEventListener(n, () => { canvas.from = null; });
    canvas.addEventListener("contextmenu", e => e.preventDefault());
    canvas.addEventListener("wheel", e => { e.preventDefault(); const c = p.drawing.camera; c.far = Math.max(.05, Math.min(40, c.far * Math.exp(e.deltaY * .001))); together(c); }, { passive: false });
  }
  function together(c) { for (const p of panes) if (p.drawing.camera !== c) Object.assign(p.drawing.camera, { yaw: c.yaw, pitch: c.pitch, far: c.far, at: [...c.at] }); touch(); }

  // ---- the bar ----
  const play = el("button.main", { onclick: () => { playing = !playing; if (playing && t >= whole - step) t = 0; bar(); } });
  const jump = n => { playing = false; t = Math.max(0, Math.min(whole, (Math.round(t / step) + n) * step)); bar(); touch(); };
  const chips = SPEEDS.map(s => el("button.chip", { onclick: () => { taste.speed = s; bar(); } }, s === 1 ? "1\u00d7" : s + "\u00d7"));
  const loop = el("button.chip", { onclick: () => { taste.loop = !taste.loop; bar(); } }, "Again and again");
  const show = { floor: "Ground", people: "Figures", bones: "Places on the figures" };
  const shows = Object.entries(show).map(([k, name]) => [k, el("button.chip", { onclick: () => { taste[k] = !taste[k]; bar(); touch(); } }, name)]);
  const back = el("select", { "aria-label": "Background", onchange: () => { taste.back = back.value; bar(); touch(); } }, Object.entries(BACKS).map(([k, [n]]) => el("option", { value: k }, n)));
  const angle = el("select", { "aria-label": "Point of view", onchange: () => { taste.view = angle.value; look(true); } }, Object.entries(VIEWS).map(([k, [n]]) => el("option", { value: k }, n)));
  slider.addEventListener("input", () => { t = +slider.value; playing = false; bar(); touch(); });
  function bar() {
    play.textContent = playing ? "Pause" : "Play";
    chips.forEach((c, i) => c.setAttribute("aria-pressed", String(SPEEDS[i] === taste.speed)));
    loop.setAttribute("aria-pressed", String(taste.loop));
    for (const [k, b] of shows) b.setAttribute("aria-pressed", String(taste[k]));
    back.value = taste.back;
    angle.value = taste.view;
    for (const p of panes) Object.assign(p.drawing, { floor: taste.floor, people: taste.people, bones: taste.bones, back: BACKS[taste.back][1] });
  }

  // the middle of what is drawn over the whole run, and how far away all of it is seen
  function look(anew) {
    const low = [Infinity, Infinity, Infinity], high = [-Infinity, -Infinity, -Infinity], seen = [[], [], []], see = p => { for (let i = 0; i < 3; i++) if (Number.isFinite(p[i])) { low[i] = Math.min(low[i], p[i]); high[i] = Math.max(high[i], p[i]); } }, note = p => p.forEach((v, i) => { if (Number.isFinite(v)) seen[i].push(v); });
    see([-.04, 0, -.03]); see([.04, .2, .03]);
    for (const l of all) if (l.run) {
      if (l.run.end.asked.some(a => a.startsWith("target+"))) { see([-.04, 0, l.set.distance]); see([.04, .2, l.set.distance]); }
      for (let i = 0; i < l.run.lines.length; i += Math.max(1, Math.floor(l.run.lines.length / 25))) {
        const f = l.run.at(i);
        for (const s of f.sprites) if (s[14][3] > .02) { const r = Math.min(Math.max(s[9], s[10]) / 2, .6); note(s[5].map(v => v - r)); note(s[5].map(v => v + r)); }
        for (const s of f.strips) for (const p of s[3]) note(p.slice(0, 3));
        for (const s of f.ribbons) if (s[2].length) { note(s[2][0].slice(0, 3)); note(s[2].at(-1).slice(0, 3)); }
        for (const s of f.meshes) note(s[2]);
      }
    }
    // a few pieces that fly far away do not decide
    seen.forEach((v, i) => { if (v.length) { v.sort((a, b) => a - b); low[i] = Math.min(low[i], v[Math.floor(v.length * .05)]); high[i] = Math.max(high[i], v[Math.ceil(v.length * .95) - 1]); } });
    low[1] = Math.max(low[1], -.02);          // (what is under the ground is not seen)
    const size = low.map((v, i) => Math.min(8, high[i] - v)), wide = Math.hypot(size[0], size[2]);
    const [, yaw, pitch] = VIEWS[taste.view];
    for (const p of panes) if (anew) Object.assign(p.drawing.camera, { yaw, pitch, far: .06 + 1.1 * Math.max(.2, size[1] / .93, wide / .93 * p.drawing.canvas.clientHeight / Math.max(1, p.drawing.canvas.clientWidth)), at: low.map((v, i) => (v + high[i]) / 2) });
    touch();
  }

  // ---- settings of the stage ----
  const change = (k, v) => { taste.set[k] = set[k] = v; clearTimeout(change.wait); change.wait = setTimeout(load, 250); };
  const number = (k, text, low, high, by) => { const i = el("input", { type: "number", min: low, max: high, step: by, value: set[k], onchange: () => { if (i.checkValidity() && i.value !== "") change(k, +i.value); else i.value = set[k]; } }); return el("label", null, text, " ", i); };
  const pose = el("select", { onchange: () => change("pose", pose.value) }, Object.entries(POSES).map(([k, n]) => el("option", { value: k, selected: k === set.pose }, n)));
  const way = el("input", { type: "text", placeholder: "vfx_hand_left:vfx_chest:3.5", value: set.carry, size: 28, onchange: () => { set.carry = way.value.trim(); load(); } });
  const given = el("textarea", { rows: 2, placeholder: "NAME=value, one a line", value: set.params, onchange: () => { set.params = given.value.trim(); load(); } });
  const settings = !options.quiet && el("details.settings", { open: Boolean(set.carry || set.params) }, el("summary", null, "The stage"),
    el("div.bar", null, number("seconds", "Seconds", .1, 60, .5), number("stop", "Stopped after", 0, 60, .5), number("distance", "Target at", .02, 20, .1), number("height", "higher by", -5, 5, .1), el("label", null, "The caster ", pose), number("seed", "Chance", 1, 999999, 1)),
    el("div.bar", null, el("label", { title: "For a projectile that the game itself carries along: from a place of the caster to one of the target, so many units a second" }, "Carry it along ", way), el("label.wide", null, "Parameters ", given)),
    el("p.note", null, "Distances in the game's units, 10 m each. \"Chance\" is the number that everything random in it comes from."));

  // ---- the parts ----
  const shown = (l, node) => l !== all[0] || !options.parts || (solo.size ? solo.has(node) : !mute.has(node));
  function parts() {
    const l = all[0];
    if (!options.parts || !l.run) return;
    const { nodes } = l.run.head, spans = new Map(), sounds = l.run.end.sounds;
    for (const [at, n, what] of l.run.end.trace) {
      const s = spans.get(n) || spans.set(n, []).get(n);
      if (what === "start") s.push([at, null]); else if (what === "stop" && s.length && s.at(-1)[1] === null) s.at(-1)[1] = at;
    }
    const kinds = new Set(["emitter", "zap", "model", "light", "projector", "sound3d", "sound"]);
    const rows = nodes.filter(([, kind]) => kinds.has(kind)).map(([n, kind, name]) => {
      const box = (which, text, title) => el("button.chip", { title, "aria-pressed": String(which.has(n)), onclick: () => { which.has(n) ? which.delete(n) : which.add(n); parts(); touch(); } }, text);
      const track = el("div.track", null, (spans.get(n) || []).map(([a, b]) => { const i = el("i.effect" + (b === null ? ".on" : ""), { title: `${seconds(a)} to ${b === null ? "the end" : seconds(b)}` }); i.style.left = 100 * a / whole + "%"; i.style.width = Math.max(.6, 100 * (Math.min(b ?? whole, whole) - a) / whole) + "%"; return i; }));
      return el("tr" + (shown(l, n) ? "" : ".off"), null, el("td.num", null, n), el("td", null, el("strong", null, name || "without a name"), " ", el("span.note", null, PARTS[kind] || kind)), el("td", null, kind.startsWith("sound") ? null : [box(solo, "Only", "Only this one, and others with this mark"), " ", box(mute, "Not", "Without this one")]),
        el("td.lane", null, track));
    });
    fill(list, el("h3", null, "Its parts ", (solo.size > 0 || mute.size > 0) && el("button.plain", { onclick: () => { solo.clear(); mute.clear(); parts(); touch(); } }, "Show all of them")), rows.length ? el("table.steps", null, el("tbody", null, rows)) : el("p", null, "It has no part that can be seen or heard."),
      sounds.length > 0 && [el("h3", null, "Its sounds ", el("small", null, "the first one takes up to a minute: the list of all sounds is read")), el("ul.plain-list", null, sounds.map(([at, n, events]) => heard(at, events)))],
      pictures(l.run.head));
  }

  function pictures({ textures, materials, models }) {
    const how = new Map();
    for (const [image, src, dst] of Object.values(materials)) how.set(image, `${src.toLowerCase()} / ${dst.toLowerCase()}`);
    const all = Object.entries(textures), shapes = Object.values(models);
    return all.length + shapes.length > 0 && el("details", null, el("summary", null, `What it is made of: ${plural(all.length, "picture")}, ${plural(shapes.length, "model")}`),
      el("div.pictures", null, all.map(([image, path]) => el("figure", { title: path }, el("img", { src: "/api/picture/" + image, alt: "", loading: "lazy" }), el("figcaption", null, fileName(path), el("div.note", null, how.get(image)))))),
      shapes.length > 0 && el("ul.plain-list", null, shapes.map(p => el("li", null, el("code", null, p)))));
  }

  // ---- what there is to say ----
  function tell() {
    const lines = [];
    for (const l of all) {
      const who = all.length > 1 ? l.name + ": " : "";
      if (l.error) lines.push([true, `${l.name || "This effect"}: ${l.error}`]);
      if (!l.run) continue;
      const { head, end } = l.run, lost = [...new Set(end.asked.filter(a => /^\w+-/.test(a)).map(a => a.replace(/^(\w+)-/, "$1's ")))];
      if (end.cut) lines.push([true, who + end.cut]);
      if (end.dropped) lines.push([true, `${who}the engine left ${plural(end.dropped, "particle")} out: more than its limits allow`]);
      if (lost.length) lines.push([false, `${who}the plain figure does not have ${lost.join(", ")}: this sits on its ground point`]);
      if (head.blade_trails) lines.push([false, `${who}${plural(head.blade_trails, "trail")} behind the blade left out, as in the game`]);
      for (const n of [...head.notes, ...end.problems].slice(0, 6)) lines.push([true, who + n]);
    }
    for (const f of new Set(panes.flatMap(p => [...p.drawing.failed]))) lines.push([true, f]);
    fill(notes, lines.length > 0 && el("ul.warnings", null, lines.map(([bad, x]) => el("li" + (bad ? ".warning" : ""), null, x))));
  }

  async function load() {
    const mine = ++turn;
    panes.forEach(p => { p.box.querySelector(".badge").hidden = false; fill(p.box.querySelector(".badge"), "Computing\u2026"); });
    const work = [...all];
    await Promise.all([0, 1].map(async () => {
      for (let l = work.shift(); l; l = work.shift()) {
        const own = { ...set, ...l.set };
        try { const r = await run(l.key, own); if (mine === turn) Object.assign(l, { run: r, error: "", ran: own }); } catch (e) { if (mine === turn) Object.assign(l, { run: null, error: e.message }); }
      }
    }));
    if (mine !== turn || dead) return;
    for (const l of all) l.set = { ...l.set, distance: set.distance };
    whole = Math.max(.1, ...all.map(l => l.run ? l.at + l.run.lines.length * l.run.head.step : 0));
    step = Math.min(...all.map(l => l.run?.head.step || 1 / 30));
    slider.max = whole;
    t = Math.min(t, whole);
    for (const p of panes) {
      const carried = p.layers.some(l => l.run?.head.request.carry), b = p.box.querySelector(".badge");
      b.hidden = !carried;
      b.title = "The straight line and its speed are of this page or of the ability's record; the effect's own file has no such way.";
      fill(b, carried && "Test: the way comes from this page, not from the effect");
    }
    look(!load.seen);
    load.seen = all.some(l => l.run);
    parts(); tell(); touch();
  }

  // ---- time ----
  function tick(now) {
    if (dead) return;
    if (!stage.isConnected) return end();
    requestAnimationFrame(tick);
    const past = Math.min(.1, (now - last) / 1000);
    last = now;
    if (playing && all.some(l => l.run) && !document.hidden) {
      t += past * taste.speed;
      if (t >= whole) { if (taste.loop) t %= whole; else { t = whole; playing = false; bar(); } }
      touch();
    }
    if (!dirty) return;
    dirty = false;
    let most = null;
    for (const p of panes) {
      const layers = p.layers.map(l => { const i = l.run ? Math.floor((t - l.at) / l.run.head.step + 1e-6) : -1; return { head: l.run?.head, frame: i >= 0 && i < l.run.lines.length ? l.run.at(i) : null, t, shown: n => shown(l, n) }; });
      const one = p.layers.find(l => l.run);
      const asked = new Set(p.layers.flatMap(l => l.run ? l.run.end.asked : []).map(a => a.replace(/[+-]/, " ")));
      p.drawing.draw(layers, { distance: set.distance, height: set.height, figure: one ? one.run.head.figure : {}, target: p.layers.some(l => l.run && (l.set.sides?.includes("t") || l.run.end.asked.some(a => a.startsWith("target+")))), asked });
      most = most && most.quads > p.drawing.counts.quads ? most : p.drawing.counts;
    }
    slider.value = t;
    clock.textContent = `${t.toFixed(2)} of ${whole.toFixed(2)} s`;
    count.textContent = most ? `Now: ${plural(most.sprites, "sprite")}, ${plural(most.arcs, "arc")}, ${plural(most.ribbons, "ribbon")}, ${plural(most.models, "model")}, ${plural(most.lights, "light")}, ${plural(most.projectors, "projector")}; ${most.quads.toLocaleString("en")} of 14,000 quads` : "";
  }
  const keys = e => {
    if (/^(INPUT|TEXTAREA|SELECT|BUTTON)$/.test(document.activeElement?.tagName) && document.activeElement !== slider || e.ctrlKey || e.altKey || e.metaKey || document.querySelector("dialog[open]")) return;
    const f = { " ": () => play.click(), ArrowLeft: () => jump(e.shiftKey ? -10 : -1), ArrowRight: () => jump(e.shiftKey ? 10 : 1), Home: () => { t = 0; touch(); }, f: () => look(true), b: () => shows[2][1].click(), l: () => loop.click() }[e.key];
    if (f) { e.preventDefault(); f(); }
  };
  const wide = new ResizeObserver(touch);
  pad.forEach(c => wide.observe(c));
  function end() { if (dead) return; dead = true; turn++; clearTimeout(change.wait); wide.disconnect(); removeEventListener("keydown", keys); for (const p of panes) p.drawing.end(); }
  addEventListener("keydown", keys);

  fill(place, el("div.player", null, stage,
    el("div.bar", null, play, el("button", { title: "One moment back (left arrow)", onclick: () => jump(-1) }, "\u2039"), el("button", { title: "One moment on (right arrow)", onclick: () => jump(1) }, "\u203a"), slider, clock),
    el("div.bar", null, chips, loop, angle, el("button.chip", { title: "All of it in the picture (F)", onclick: () => look(true) }, "Find it"), shows.map(s => s[1]), back), settings || null, count, notes, options.before, list,
    el("details", null, el("summary", null, "What is not as in the game"), el("p.note", null, "NicJK's own code computes this from SWTOR's files, so places, sizes, colours and times are those that NicJK shows. Whether SWTOR shows the same is not proved by it. The page draws no glow, no map with its light, no skins or clothes, and no projector on a figure. The figure is a plain one of 1.9 m that does not move."))));
  bar();
  load();
  last = performance.now();
  requestAnimationFrame(tick);
  place.view = { get state() { return { t, whole, playing, waiting: panes.reduce((n, p) => n + p.drawing.waiting(), 0), counts: panes.map(p => p.drawing.counts), loaded: all.filter(l => l.run).length, errors: all.map(l => l.error).filter(Boolean) }; }, set(x) { playing = false; t = x; bar(); touch(); } };
  return end;
}

function heard(at, events) {
  const event = events.split(",")[0].trim(), sound = new Audio();
  const b = el("button.chip", { onclick: async () => {
    if (!sound.paused) { sound.pause(); b.textContent = "Listen"; return; }
    b.disabled = true;
    b.textContent = "Reading\u2026";
    try {
      if (!sound.src) {
        const r = await fetch("/api/sound/" + encodeURIComponent(event));
        if (!r.ok) throw new Failed((await r.json().catch(() => ({}))).error || "No sound.", r.status);
        sound.src = URL.createObjectURL(await r.blob());
        sound.onended = () => { b.textContent = "Listen"; };
      }
      sound.currentTime = 0;
      await sound.play();
      b.textContent = "Stop";
    } catch (e) { b.textContent = "Listen"; if (!b.nextSibling?.classList?.contains("bad-text")) b.after(el("span.bad-text", null, " ", e.message)); }
    b.disabled = false;
  } }, "Listen");
  return el("li", null, at !== null && [seconds(at), " "], el("code", null, event), " ", b);
}

export const effectView = (place, o) => player(place, [{ title: "", layers: [{ key: o.key, name: fileName(o.path || o.display || o.key), at: 0, set: {} }] }], { parts: true });

// ---- several beside each other: #area=compare&keys=<key>,<key> ----
const listed = () => (where().keys || "").split(",").filter(k => /^[0-9a-f]{16}$/.test(k)).slice(0, 4);
const waiting = () => { try { return JSON.parse(sessionStorage.compare || "[]"); } catch { return []; } };
export function compareWith(key) {
  const keys = [...new Set([...waiting(), key])].slice(-4);
  sessionStorage.compare = JSON.stringify(keys);
  go({ area: "compare", keys: keys.join(",") });
}

export function compare(main) {
  let end = null, now = null;
  return { show() {
    const keys = listed();
    if (now === keys.join()) return;
    now = keys.join();
    sessionStorage.compare = JSON.stringify(keys);
    end?.();
    end = null;
    const place = el("div"), found = el("ul.plain-list"), change = ks => go({ area: "compare", keys: ks.join(",") });
    const box = el("input", { type: "search", placeholder: "Add an effect: words of its path", "aria-label": "Add an effect", oninput: () => {
      clearTimeout(box.wait);
      const mine = box.turn = (box.turn || 0) + 1;
      box.wait = setTimeout(async () => {
        if (!box.value.trim()) return fill(found);
        try {
          const o = await ask("/api/search?" + query({ q: box.value, kind: "fxspec", n: 12 }));
          if (mine === box.turn) fill(found, o.rows.map(r => { const [key, path] = named(r); return el("li", null, el("button.plain", { disabled: keys.length > 3 || keys.includes(key), onclick: () => change([...keys, key]) }, path || key)); }), few(o.rows, o.total, "effect"));
        } catch (e) { if (mine === box.turn) fill(found, problem(e)); }
      }, 250);
    } });
    fill(main, el("div.compare", null, el("div.bar", null, box, el("span.note", null, keys.length > 3 ? "Four is the most." : "Up to four, with one clock and one camera.")), found, place));
    if (!keys.length) return void fill(place, el("div.empty", null, el("h2", null, "Nothing to compare yet"), el("p", null, "Add effects above, or press \"Compare\" on the page of one.")));
    Promise.all(keys.map(k => ask("/api/effect/" + k).catch(e => ({ key: k, error: e.message })))).then(os => {
      if (now !== keys.join()) return;
      const title = o => [link({ area: "effects", effect: o.key, tab: "view" }, fileName(o.path || o.display || o.key)), " ", el("button.plain", { title: "Take it away", onclick: () => change(keys.filter(k => k !== o.key)) }, "\u00d7")];
      end = player(place, os.map(o => ({ title: title(o), layers: [{ key: o.key, name: fileName(o.path || o.display || o.key), at: 0, set: {} }] })));
    });
  } };
}
const named = r => Array.isArray(r) ? [r.find(x => typeof x === "string" && /^[0-9a-f]{16}$/.test(x)), r.find(x => typeof x === "string" && x.startsWith("/"))] : [r.key, r.path];

// ---- an ability: its effects at the times that its record gives ----
const side = w => w === "Target" || w === "GroundTarget" ? "t" : "c";

export function abilityView(place, o) {
  const cast = +(o.facts.find(f => f[0] === "cast")?.[1] || 0), channel = +(o.facts.find(f => f[0] === "channel")?.[1] || 0), layers = [], silent = [];
  o.appearances.forEach((a, i) => {
    const begins = a.begins.flatMap(b => b.at).filter(Number.isFinite);
    for (const s of a.steps) for (const d of s.do) {
      if (d.what === "sound") { for (const e of d.events) if (!silent.includes(e)) silent.push(e); continue; }
      if (!d.effect || d.what !== "effect" && d.what !== "projectile") continue;
      const at = begins.length && s.at !== null ? begins[0] + s.at + (d.delay || 0) : null, params = (d.params || []).filter(([k, v]) => /^@?[A-Z0-9_]{1,63}$/.test(k) && /^[ -~]{0,256}$/.test(v)).map(([k, v]) => `${k}=${v}`).join("\n");
      const carry = d.what === "projectile" && d.speed ? `${/^\w{1,40}$/.test(d.from || "") ? d.from : "vfx_aim01"}:${/^\w{1,40}$/.test(d.to || "") ? d.to : "vfx_chest"}:${+(+d.speed).toFixed(3)}` : "";
      const own = !i || begins[0] < cast ? Math.max(.1, cast + channel - (at || 0)) : 2;
      layers.push({ key: d.effect, name: fileName(d.path), look: a.fqn, at, on: at !== null, sure: s.sure, if: s.conditions.map(([c]) => c).join(" and "),
        set: { params, carry, distance: o.distance, sides: d.what === "projectile" ? "ct" : side(d.caster) + (d.target ? side(d.target) : side(d.caster)), stop: carry ? 60 : d.loop ? own : 60, seconds: Math.min(20, (d.loop ? own : 0) + 4) } });
    }
  });
  if (!layers.length) return void fill(place, el("p", null, "This ability names no effect that is in the archives.")), () => {};
  const view = el("div"), many = layers.length > 12;
  if (many) layers.forEach((l, i) => { l.on = l.on && i < 12; });
  let end = null;
  const start = () => { end?.(); const on = layers.filter(l => l.on); end = on.length ? player(view, [{ title: "", layers: on.map(l => ({ key: l.key, name: l.name, at: l.at || 0, set: { ...l.set } })) }], { quiet: true, set: { pose: "stand", distance: o.distance, height: 0, seed: 1 } }) : (fill(view, el("p", null, "Choose at least one of its effects.")), null); };
  fill(place, el("p", null, "Its effects at the times that the record gives, or that this page has worked out from it. What depends on a condition is shown as if that were true. No hit is computed and nobody moves."),
    el("table.steps", null, el("tbody", null, layers.map(l => {
      const c = el("input", { type: "checkbox", checked: l.on, "aria-label": "Show it", onchange: () => { l.on = c.checked; start(); } });
      const when = el("input", { type: "number", min: 0, max: 60, step: .1, value: l.at === null ? "" : +l.at.toFixed(3), placeholder: "?", "aria-label": "Begins after so many seconds", onchange: () => { if (when.checkValidity()) { l.at = when.value === "" ? null : +when.value; if (l.on) start(); } } });
      return el("tr", null, el("td", null, c), el("td", null, when, " s", l.at !== null && !l.sure && el("span.guess-mark", { title: "Worked out, not in the record" }, " ?")), el("td", null, link({ area: "effects", effect: l.key, tab: "view" }, l.name), el("div.note", null, l.look, l.if && ` \u00b7 only if ${l.if}`, l.at === null && " \u00b7 the record does not say when")));
    }))), many && el("p.note", null, "The first 12 are chosen; more at once take long to compute."), silent.length > 0 && el("details", null, el("summary", null, plural(silent.length, "sound") + " of the record"), el("ul.plain-list", null, silent.map(e => /^play_\w+$/i.test(e) ? heard(null, e) : el("li", null, el("code", null, e))))), view);
  start();
  return () => end?.();
}
