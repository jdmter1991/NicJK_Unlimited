// One effect or particle: what it is, its parts, conditions, files, who names it, its fields as the game has them.
import { ask, bytes, el, few, fileName, fill, go, later, link, plural, put, query, seconds, table, where } from "./app.js";
import { collect, pack } from "./library.js";
import { compareWith, effectView } from "./view.js";
import { PARTS, states, uses } from "./words.js";

const TABS = { overview: "Overview", view: "View", parts: "Parts", files: "Files it needs", callers: "Who names it", fields: "Fields", compiled: "Compiled" };
const EVENTS = { ONFXSTART: "starts", ONFXSTOP: "stops", ONFXTIMEOUT: "ends by its time", ONFXTICK: "goes off", ONTARGETACHIEVED: "reaches its target", ONTARGETINGCOMPLETE: "is done with its target", ONTRANSFORMARCAPEX: "is at the top of its arc",
  ONANIMATIONNOTE: "gets a note of the animation" };
const STOPS = { HIDE: "gone at once when it stops", FADEOUT: "fades out when it stops" };

const toEffect = (key, path, text) => link({ ...only(), effect: key, tab: where().tab || "" }, text || path || key);
const only = () => { const { area, q, kind, sort } = where(); return JSON.parse(JSON.stringify({ area: "effects", q: area === "effects" ? q : undefined, kind, sort })); };
export const toAbility = (id, text) => link({ area: "abilities", ability: id }, text);

export function effect(place, key, tab, fresh) {
  if (!(tab in TABS)) tab = "overview";
  const body = place.querySelector(".tab");
  if (!fresh && body && place.about) { choose(place, tab); return show(body, place.about, tab); }
  later(place, () => ask("/api/effect/" + key), o => {
    place.about = o;
    place.scrollTop = 0;
    const one = el("div.tab");
    const kids = [head(o), el("div.tabs", { role: "tablist" }, Object.entries(TABS).filter(([k]) => o.kind === "fxspec" || k !== "parts" && k !== "compiled").map(([k, name]) =>
      el("button", { role: "tab", "data-tab": k, "aria-selected": String(k === tab), onclick: () => go({ tab: k === "overview" ? null : k }, true) }, name, k === "parts" && el("small", null, o.nodes.length - 1)))), one];
    show(one, o, o.kind === "fxspec" || tab !== "parts" && tab !== "compiled" ? tab : "overview");
    return kids;
  });
}

function choose(place, tab) {
  for (const b of place.querySelectorAll("[data-tab]")) b.setAttribute("aria-selected", b.dataset.tab === tab);
}

function show(place, o, tab) {
  place.turn = (place.turn || 0) + 1;
  if (tab === "overview") return fill(place, overview(o));
  if (tab === "view") return void effectView(place, o);
  if (tab === "parts") return fill(place, parts(o));
  if (tab === "files") return later(place, () => ask(`/api/effect/${o.key}/tree`), tree);
  if (tab === "callers") return later(place, () => ask(`/api/effect/${o.key}/callers`), callers);
  if (tab === "compiled") return later(place, () => ask(`/api/effect/${o.key}/compiled`), c => [el("p.note", null, "This is what the engine reads: the parts by number, the times in ticks of 10,000,000 a second."), el("pre.code", null, c.text)]);
  return fields(place, o);
}

function head(o) {
  const copy = el("button.plain", { title: "Copy the path", onclick: () => navigator.clipboard.writeText(o.path || o.key).then(() => { copy.textContent = "Copied"; setTimeout(() => copy.textContent = "Copy", 1500); }) }, "Copy");
  return el("header.head", null, el("h2.path", null, o.path || `Path not known, key ${o.key}`, " ", copy),
    o.other_name && el("p", null, "Inside the file it is called ", el("q", null, o.display), ". That is only a name somebody left there: the path is what counts."),
    !o.path && o.display && el("p", null, "Inside the file it is called ", el("q", null, o.display), "."),
    el("div.tags", null, uses(o.use, o.sure), states(o.support)),
    o.kind === "fxspec" && el("div.actions", null, el("button", { onclick: () => collect([{ effect: o.key }], fileName(o.path || o.display || "").replace(/\.fxspec$/, "")) }, "Add to a collection\u2026"), el("button", { title: "Beside other effects, with one clock", onclick: () => compareWith(o.key) }, "Compare"),
      el("button", { disabled: !o.path, title: o.path ? "" : "The packer needs its path", onclick: () => pack([{ effect: o.key }], fileName(o.path).replace(/\.fxspec$/, "")) }, "Make a package\u2026")));
}

function overview(o) {
  const errors = o.warnings.filter(w => w.level !== "info"), notes = o.warnings.filter(w => w.level === "info");
  const what = w => [el("strong", null, w.text), w.value && [": ", w.value], (w.field || w.node > 0) && el("span.note", null, ` (${[w.node > 0 && nodeName(o, w.node), w.field].filter(Boolean).join(", ")})`), w.more && el("span.note", null, ` and ${w.more} more like it`)];
  const count = {};
  for (const n of o.nodes) if (n.kind !== "master") count[n.kind] = (count[n.kind] || 0) + 1;
  const facts = [["Key", el("code", null, o.key)], ["Found in", o.archive === "loose" ? "a loose file on this PC, not the game's archives" : o.archive], ["Build of the game", o.build], ["Size", bytes(o.size)], ["SHA-256", el("code.long", null, o.sha256)]];
  if (o.kind === "fxspec") facts.unshift(["Parts", Object.entries(count).map(([k, n]) => plural(n, PARTS[k] || k, k === "shake" ? "camera shakes" : undefined)).join(", ") || "none"]);
  return [
    el("div.columns", null,
      el("section", null, el("h3", null, "What it is used for"), o.uses.length ? el("ul.why", null, o.uses.map(u => el("li", null, el("span.tag.use" + (u.sure ? "" : ".guess"), null, u.use === "npc" ? "NPC" : u.use), " ", REASON[u.reason] || u.reason,
        u.from.map(f => el("div.from", null, u.through ? toEffect(u.through, f) : f.split(" in ").map((x, i) => [i ? " in " : "", el("code", null, x)]))), u.more > 0 && el("div.from.note", null, `and ${u.more} more`)))) : el("p", null, "No record, object or map that is known here says what it is for."),
        el("p.count-line", null, named(o))),
      el("section", null, el("h3", null, "The file"), table(null, facts, ".facts"))),
    el("section", null, el("h3", null, "What is wrong with it"), errors.length ? el("ul.warnings", null, errors.map(w => el("li." + w.level, null, what(w)))) : el("p", null, "Nothing is known to be wrong."),
      notes.length > 0 && el("details", null, el("summary", null, plural(notes.length, "remark") + " without effect on what is seen"), el("ul.warnings", null, notes.map(w => el("li", null, what(w)))))),
    o.doc && el("section", null, el("h3", null, "What its makers wrote into it"), el("pre.doc", null, o.doc)),
    o.settings.length > 0 && el("section", null, el("h3", null, "Settings of the particle"), table(null, o.settings.map(([k, v]) => [el("code", null, k), v]), ".facts")),
  ];
}

const REASON = { record: "says a record", "words of a name": "only by the words of a name", "the effect's path": "only by its path", "through a file that starts it": "through a file that starts it" };

function named(o) {
  const by = [[o.used_fx, "other file"], [o.used_abl, "ability", "abilities"], [o.used_obj, "object of the game", "objects of the game"], [o.used_map, "place in extracted maps", "places in extracted maps"]].filter(([n]) => n);
  return by.length ? "Named by " + by.map(([n, a, b]) => plural(n, a, b)).join(" \u00b7 ") : "Nothing that is known here names it";
}

const nodeName = (o, n) => { const x = o.nodes[n]; return x ? x.kind === "master" ? "the whole effect" : `${x.name || "without a name"} (${PARTS[x.kind] || x.kind} ${n})` : "part " + n; };

function when(o, w, word) {
  if (w.event === "NEVER") return word === "when" ? "never by itself" : "no end of its own";
  const who = w.by.length ? w.by.map(n => o.nodes[n]?.kind === "master" ? "the effect" : nodeName(o, n)).join(", ") : "a part that is not there";
  return [w.delay ? `${word === "when" ? "" : word + " "}${seconds(w.delay)} after ` : word + " ", who, " ", EVENTS[w.event] || w.event];
}

function parts(o) {
  const rows = o.nodes.filter(n => n.kind !== "master").map(n => {
    const more = [n.timer && `goes off by its timer: ${n.timer}`, n.timeout && `ends after ${seconds(n.timeout)}`, STOPS[n.how], n.order && n.order !== "0" && `drawing order ${n.order}`].filter(Boolean);
    return el("tr" + (n.why ? ".off" : ""), null, el("td.num", null, n.n), el("td", null, el("strong", null, n.name || "without a name"), el("div.note", null, PARTS[n.kind] || n.kind, n.owner.length ? [" of ", n.owner.map(x => nodeName(o, x)).join(", ")] : "")),
      el("td", null, when(o, n.start, "when"), el("div.note", null, when(o, n.stop, "until"))),
      el("td", null, n.bone && el("code", null, n.bone), " ", n.attach === "NOTHING" ? "in the world" : n.attach === "CASTER" ? "on the caster" : n.attach === "TARGET" ? "on the target" : n.attach_to.length ? "on " + n.attach_to.map(x => nodeName(o, x)).join(", ") : n.attach),
      el("td", null, n.resource && el("code", null, n.resource), n.why && el("div.warn-text", null, n.why), more.length > 0 && el("div.note", null, more.join(" \u00b7 "))));
  });
  return [rows.length ? table(["No.", "Part", "Begins and ends", "Where", "What it shows"], rows) : el("p", null, "It has no parts."),
    el("h3", null, "Conditions and parameters"), o.conditions.length ? [el("p.note", null, "A name with @ takes its value from the ability that plays the effect; the others have to be true when it starts."),
      table(["Part", "Name", "Value", ""], o.conditions.map(c => [nodeName(o, c.n), el("code", null, c.name), el("code", null, c.value), c.off ? "not looked at (switched off in the file)" : ""]))] : el("p", null, "None of its parts depends on a condition.")];
}

const STATES = { found: ["found", "ok"], rule: ["found by a rule", "ok"], again: ["see above", "same"], missing: ["missing", "bad"], engine: ["built in", "ok"], event: ["sound event", "ok"], unsupported: ["not played", "warn"],
  unknown: ["not understood", "warn"], unasked: ["not asked", "same"], loop: ["starts itself", "warn"], damaged: ["damaged", "bad"], cut: ["not followed", "warn"] };

function tree(o) {
  const line = r => {
    const [label, cls] = STATES[r.state];
    const item = el("li." + cls, { id: "file" + r.n, "data-up": r.up, "data-n": r.n });
    const go_ = r.see !== undefined && el("button.plain", { onclick: () => { const x = document.getElementById("file" + r.see); for (let u = x; u; u = u.parentElement.closest("li")) u.querySelector(":scope > details")?.setAttribute("open", ""); x.scrollIntoView({ block: "center" }); x.classList.add("flash"); setTimeout(() => x.classList.remove("flash"), 1500); } }, "show");
    const text = r.path || r.key || r.original;
    const name = [el("span.state", null, label), " ", el("span.kind", null, r.kind), " ", r.n && ["effect", "particle"].includes(r.kind) && !["missing", "cut"].includes(r.state) ? toEffect(r.key, text) : el("span.file", null, text), " ", go_,
      r.times > 1 && el("span.note", null, ` ${r.times} times`), r.field && el("div.note", { title: r.original }, r.field, r.state === "rule" && ` says only ${r.original}`),
      r.why && r.state !== "engine" && el("div." + (cls === "ok" || cls === "same" ? "note" : cls + "-text"), null, r.why), r.chain && el("div.note", null, "through ", r.chain.map(fileName).join(" \u203a "))];
    return [item, name];
  };
  const made = o.rows.map(line);
  const kids = o.rows.map(() => []);
  o.rows.forEach(r => { if (r.up !== null) kids[r.up].push(r.n); });
  const build = n => {
    const [item, name] = made[n];
    return kids[n].length ? put(item, el("details", { open: true }, el("summary", null, name), el("ul.tree", null, kids[n].map(build)))) : put(item, name);
  };
  const count = (...states) => o.rows.filter(r => states.includes(r.state)).length;
  const bad = count("missing", "damaged"), unasked = count("unasked");
  return [el("p", null, `${plural(o.files, "file")} that start or show something, ${bytes(o.bytes)}. `, bad ? el("strong.bad", null, `${plural(bad, "file")} missing or damaged.`) : unasked ? "" : "Nothing is missing.",
    unasked > 0 && el("span.warn-text", null, ` Whether ${plural(unasked, "texture or model is", "textures and models are")} there is not known: no archives were asked.`)), el("ul.tree.top", null, build(0))];
}

function callers(o) {
  const box = (title, part, one, many, show, count) => part.total > 0 && el("section", null, el("h3", null, title, " ", el("small", null, count || part.total.toLocaleString("en"))), show(part.rows), few(part.rows, part.total, one, many));
  const files = rows => el("ul.plain-list", null, rows.map(([k, p, name]) => el("li", null, toEffect(k, p, p || `${k} (inside: ${name})`))));
  const names = rows => el("ul.plain-list", null, rows.map(([n]) => el("li", null, el("code", null, n))));
  const all = [
    box("Effects that start it", o.effects, "effect", "effects", files), box("Particles that start it", o.particles, "particle", "particles", files),
    box("Abilities that play it", o.abilities, "place", "places", rows => table(["Ability", "Name", "Appearance", "Stage"], rows.map(([id, fqn, name, look, stage, how]) => [toAbility(id, fqn), name || el("span.note", null, "none"), look ? el("code", null, look) : "named by the ability itself", [look ? stage : "", how === "proj" ? ", as a projectile" : ""]])),
      o.abilities.total > o.abilities.abilities && `${o.abilities.abilities.toLocaleString("en")}, in ${plural(o.abilities.total, "place")}`),
    box("Appearances that no ability plays", o.appearances, "appearance", "appearances", rows => el("ul.plain-list", null, rows.map(([, fqn, stage]) => el("li", null, el("code", null, fqn), el("span.note", null, " stage ", stage))))),
    box("Scenes", o.scenes, "scene", "scenes", names), box("Maps", o.maps, "map", "maps", names), box("Other objects, and how many of a kind", o.objects, "object", "objects", names)];
  return all.some(Boolean) ? all : el("p", null, "No effect, particle, ability, scene, object or extracted map that is known here names it. The game's own program could still do so.");
}

function fields(place, o) {
  const text = place.asText === true;
  const top = el("div.bar", null, el("button.chip", { "aria-pressed": String(!text), onclick: () => { place.asText = false; fields(place, o); } }, "As a list"), el("button.chip", { "aria-pressed": String(text), onclick: () => { place.asText = true; fields(place, o); } }, "As the game has it"));
  const find = el("input", { type: "text", placeholder: "Find a field or value", "aria-label": "Find a field or value" });
  later(place, () => ask(`/api/effect/${o.key}/raw?` + query({ text: text ? "1" : "" })), r => {
    if (r.text !== undefined) return [top, el("pre.code", null, r.text)];
    const rows = r.rows.map(([depth, name, value]) => { const tr = el("tr" + (value === "" ? ".empty-value" : ""), null, el("td", null, name), el("td", null, value)); tr.firstChild.style.paddingLeft = 8 + depth * 18 + "px"; tr.text = (name + " " + value).toLowerCase(); return tr; });
    find.addEventListener("input", () => { const q = find.value.toLowerCase(); for (const tr of rows) tr.hidden = !tr.text.includes(q); });
    put(top, find);
    return [top, r.cut && el("p.warn-text", null, "The file is longer than this list."), table(["Field", "Value"], rows, ".fields")];
  });
}
