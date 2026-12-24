// The abilities: a list, and one ability with its rules and what it shows when.
import { ask, el, fill, fileName, go, later, link, plural, put, query, seconds, table, where } from "./app.js";
import { packAll, rowList, searchBox } from "./browse.js";
import { drafts } from "./draft.js";
import { collect, pack } from "./library.js";
import { abilityView } from "./view.js";
import { USE, uses } from "./words.js";

const HELP = [
  ["force_storm", "words of the record's name, of the shown name, or the number"],
  ["name:lightning", "only the shown name"],
  ["class:sorcerer  discipline:lightning", "of this class or discipline"],
  ["npc:malgus", "a character has it"],
  ["effect:si_storm  appearance:cast  animation:lightning", "plays such an effect, appearance or animation"],
  ["use:player  only:companion", "one of its uses, or its only use"],
];
const TABS = { timeline: "What is shown when", view: "View", rules: "Rules", record: "Effects of the record", draft: "Draft a power" };

const facts = f => [f.cast && `cast ${seconds(f.cast)}`, f.channel && `channel ${seconds(f.channel)}`, f.cooldown && `cooldown ${seconds(f.cooldown)}`, f.range && `range ${f.range}`, f.target && f.target.replace(/^tgtRule/, "")].filter(Boolean).join(" \u00b7 ");

export function abilities(main) {
  let shown = null, id = null, tab = null, distance = null;
  const row = ([n, fqn, name, use, sure, effects, f]) => el("div.row.wide", { role: "option", "data-id": n }, el("div.what", null, el("div.name", null, name || "without a shown name"), el("div.under", { title: fqn }, fqn), el("div.tags", null, uses(use, sure)), el("div.under", null, facts(f))),
    el("div.by", null, plural(effects, "effect")));
  const packIt = packAll("abilities");
  const rows = rowList((from, n) => ask("/api/abilities?" + query({ q: where().q || "", from, n })), row, k => go({ ability: k }), packIt);
  const box = searchBox("Search abilities", "Search: words, a number, or class:sorcerer", USE.slice(0, 4).map(([k, , name]) => ["use:" + k, name]), ["class", "discipline"], HELP, q => go({ q }, true));
  const detail = el("section.detail", { "aria-label": "The ability" });
  fill(main, el("div.split", null, el("section.side", { "aria-label": "Search" }, box.box, el("div.bar", null, rows.head, packIt), rows.list), detail));
  return { show(w) {
    box.set(w.q || "");
    rows.mark(w.ability);
    if (w.q !== shown || shown === null) { shown = w.q || ""; rows.load(); shown = w.q; }
    if (w.ability === id && w.tab === tab && w.distance === distance && detail.childNodes.length) return;
    if (!w.ability) fill(detail, el("div.empty", null, el("h2", null, "Nothing is chosen"), el("p", null, "Choose an ability on the left. Its record is read from the installed game: what it costs, whom it takes, and which effects, animations and sounds it shows at what time.")));
    else if (w.ability !== id || w.distance !== distance || !detail.about) ability(detail, w.ability, w.tab || "timeline", w.distance);
    else pick(detail, w.tab || "timeline");
    id = w.ability;
    tab = w.tab;
    distance = w.distance;
  } };
}

function ability(place, id, tab, distance, again) {
  place.about = null;
  const wait = setTimeout(() => { if (!place.about) fill(place, el("p.wait", null, "Reading the record from the game's files. The first time takes about 10 to 20 seconds, longer when the computer is busy.")); }, 600);
  later(place, () => ask(`/api/ability/${id}?` + query({ distance, refresh: again ? "1" : "" })).finally(() => clearTimeout(wait)), o => {
    place.about = o;
    place.scrollTop = 0;
    const one = el("div.tab");
    setTimeout(() => pick(place, tab));
    return [head(place, o), el("div.tabs", { role: "tablist" }, Object.entries(TABS).map(([k, name]) => el("button", { role: "tab", "data-tab": k, onclick: () => go({ tab: k === "timeline" ? null : k }, true) }, name))), one];
  });
}

function pick(place, tab) {
  if (!(tab in TABS)) tab = "timeline";
  for (const b of place.querySelectorAll("[data-tab]")) b.setAttribute("aria-selected", b.dataset.tab === tab);
  const one = place.querySelector(".tab");
  if (!one || !place.about) return;
  if (tab === "draft") drafts(one, place.about);
  else if (tab === "view") abilityView(one, place.about);
  else fill(one, { timeline, rules, record }[tab](place.about));
}

function head(place, o) {
  const keys = o.who ? o.who.effects.map(([k]) => ({ effect: k })) : [];
  const short = o.fqn.split(".").pop();
  return el("header.head", null, el("h2.path", null, o.fqn), el("p", null, el("strong", null, o.name || "Without a shown name"), " \u00b7 number ", el("code", null, o.id), " \u00b7 read ", o.read, o.build && [" from ", o.build], " ", el("button.plain", { onclick: () => ability(place, o.id, where().tab || "timeline", where().distance, true) }, "read again")),
    o.description && el("p.note", null, o.description),
    o.who && el("div.tags", null, uses(o.who.use.reduce((a, [b]) => a | b, 0), o.who.use.reduce((a, [b, why]) => why === "record" ? a | b : a, 0)), o.who.groups.map(([, name, why]) => el("span.tag.plain" + (why === "record" ? "" : ".guess"), { title: why === "record" ? "" : "Only by the words of its name" }, name))),
    el("div.actions", null, el("button", { disabled: !o.who, onclick: () => collect([{ ability: o.id }], short) }, "Add to a collection\u2026"), el("button", { disabled: !keys.length, onclick: () => pack([{ ability: o.id }], short) }, `Make a package of its ${plural(keys.length, "effect")}\u2026`)));
}

// ---- what is shown when ----
const DO = { effect: "effect", projectile: "projectile", animation: "animation", sound: "sound", other: "other" };
const at = t => t === null ? "\u2013" : seconds(t);

function doing(o, d, s) {
  if (d.what === "effect" || d.what === "projectile" && d.path) return { name: d.effect ? link({ area: "effects", effect: d.effect }, d.path) : [d.path, " ", el("span.bad-text", null, "not in the archives")],
    more: d.what === "projectile" ? flight(d) : [where_(d), d.loop && "until it is stopped", d.params.map(([k, v]) => `${k} = ${v}`).join(", ")] };
  if (d.what === "projectile") return { name: ["without an effect of its own", d.model && [", model ", el("code", null, d.model)]], more: flight(d) };
  if (d.what === "animation") return { name: el("code", null, d.name), more: ["of the " + d.whose, d.length ? `${seconds(d.length)} long` : "length not known", d.loops && "again and again", d.also > 0 && `other weapons: ${plural(d.also, "other clip")}`] };
  if (d.what === "sound") return { name: d.events.map((e, i) => [i ? ", " : "", el("code", null, e)]), more: [where_(d), d.delay && `${seconds(d.delay)} later`] };
  return { name: d.name, more: [d.text] };
}
const flight = d => [`from ${d.from || "the caster"} to ${d.to || "the target"}`, d.speed && `${d.speed} units a second`, d.time && `always ${seconds(d.time)}`, d.near && `"near" from ${d.near} units`, d.way && d.way !== "Default" && d.way];
const where_ = d => d.caster === d.target ? "on the " + place_(d.caster) : `from the ${place_(d.caster)} to the ${place_(d.target)}`;
const place_ = w => ({ Caster: "caster", Target: "target", GroundTarget: "chosen ground", "": "caster" })[w] || w;
const dots = xs => xs.flat().filter(Boolean).join(" \u00b7 ");

const goesOn = a => a.steps.some(s => s.do.some(d => d.loop || d.loops));

function timeline(o) {
  const cast = +(o.facts.find(f => f[0] === "cast")?.[1] || 0), channel = +(o.facts.find(f => f[0] === "channel")?.[1] || 0);
  const far = el("input", { type: "number", min: 0.1, max: 100, step: 0.5, value: o.distance, "aria-label": "Distance to the target", onchange: () => { if (+far.value > 0) go({ distance: +far.value === 1 ? null : String(+far.value) }, true); } });
  const whole = Math.max(cast + channel, 0.5, ...o.appearances.flatMap(a => a.begins.flatMap(b => b.at.map(t => t + Math.max(a.length, 0.1)))));
  const bar = (from, to, max, cls, title) => { const b = el("i." + cls, { title }); b.style.left = 100 * from / max + "%"; b.style.width = Math.max(0.6, 100 * (to - from) / max) + "%"; return b; };
  const scale = max => { const step = [0.1, 0.25, 0.5, 1, 2, 5, 10, 20, 60].find(s => max / s <= 8) || 120, out = []; for (let t = 0; t <= max * 0.94; t += step) { const m = el("span", null, +t.toFixed(2)); m.style.left = 100 * t / max + "%"; out.push(m); } return el("div.scale", null, out); };
  const track = (...bars) => el("div.track", null, bars);
  const over = el("table.lanes", null, el("tbody", null,
    el("tr", null, el("th", null, "seconds"), el("td", null, scale(whole))),
    (cast > 0 || channel > 0) && el("tr", null, el("th", null, cast ? "cast" : "channel"), el("td", null, track(cast > 0 && bar(0, cast, whole, "cast", `cast ${seconds(cast)}`), channel > 0 && bar(cast, cast + channel, whole, "cast", `channel ${seconds(channel)}`)))),
    o.appearances.map((a, i) => el("tr", null, el("th", null, el("a", { href: "#", onclick: e => { e.preventDefault(); document.getElementById("look" + i).scrollIntoView({ behavior: "smooth" }); } }, a.fqn.split(".").slice(-2).join("."))), el("td", null, a.begins.some(b => b.at.length) ? track(a.begins.flatMap(b => b.at.map(t => goesOn(a) && b.at.length === 1 ? bar(t, whole, whole, (b.sure ? "sure" : "guess") + ".on", `${b.text}: from ${seconds(t)} until it is stopped`) : bar(t, t + a.length, whole, b.sure ? "sure" : "guess", `${b.text}: ${seconds(t)}`)))) : el("span.note", null, a.begins.map(b => b.text).join(", ") || "when it begins is not in the record"))))));
  return [
    el("div.bar", null, el("label", null, "Distance to the target ", far, " units (10 m each)"), el("span.key", null, el("i.sure"), " from the record ", el("i.guess"), " worked out", el("i.sure.on"), " until it is stopped")),
    o.appearances.length ? over : el("p", null, "This ability shows nothing of its own."),
    o.appearances.map((a, i) => {
      const max = Math.max(a.length, 0.5, ...a.steps.map(s => (s.at || 0) + 0.1));
      const rows = a.steps.flatMap(s => (s.do.length ? s.do : [{ what: "other", name: "nothing", text: "" }]).map((d, k) => {
        const x = doing(o, d, s);
        const begin = s.at === null ? null : s.at + (d.delay || 0);
        const next = d.what === "projectile" && a.steps.find(t => t.at !== null && t.when.some(w => w === `projectile '${d.name}' hits`));
        const on = d.loop || d.loops ? ".on" : "";
        const end = begin === null ? 0 : on ? max : d.length ? begin + d.length : next ? next.at : begin;
        return el("tr" + (s.at === null ? ".off" : "") + (k ? "" : ".first"), null, el("td.time", { title: s.why }, k ? "" : [at(s.at), s.at !== null && !s.sure && el("span.guess-mark", { title: "Worked out, not in the record" }, " ?")]), el("td.kind", null, DO[d.what]),
          el("td", null, x.name, el("div.note", null, dots(x.more)), !k && (s.why !== "the start" || s.conditions.length > 0) && el("div.note", null, "stage ", s.stage, s.why !== "the start" && [": ", s.why], s.conditions.length > 0 && [" \u00b7 only if ", s.conditions.map(([c, p]) => p ? `${c} (${p})` : c).join(" and ")])),
          el("td.lane", null, begin !== null && track(bar(begin, Math.min(end, max), max, d.what + (s.sure ? "" : ".maybe") + on, `${at(begin)}${on ? " until it is stopped" : end > begin ? " to " + at(end) : ""}`))));
      }));
      return el("section.look", { id: "look" + i }, el("h3", null, a.fqn), el("p", null, a.begins.length ? a.begins.map((b, k) => [k ? "; " : "Begins ", b.text, b.effect && el("span.note", null, ` (effect ${b.effect}, part ${b.sub})`)]) : "The record does not say when it begins", ".", a.length > 0 && ` What has a time in it is over after ${seconds(a.length)}.`),
        a.found ? rows.length ? el("table.steps", null, el("thead", null, el("tr", null, el("th", null, "After"), el("th", null, "What"), el("th", null, ""), el("th.lane", null, scale(max)))), el("tbody", null, rows)) : el("p", null, "It has no stages.") : el("p.bad-text", null, "The client's data does not have this appearance."));
    }),
    o.problems.length > 0 && el("section", null, el("h3", null, "What this page could not make sense of"), el("ul", null, o.problems.map(p => el("li", null, p)))),
  ];
}

// ---- its rules ----
const value = v => Array.isArray(v) ? v.map(value).join(", ") : v === true ? "yes" : v === false ? "no" : typeof v === "object" && v !== null ? JSON.stringify(v) : String(v);

function rules(o) {
  const w = o.who;
  return [
    el("div.columns", null,
      el("section", null, el("h3", null, "Cost, times and target"), table(null, [...o.facts.map(([what, v, unit, field]) => [what, field === "ablGlobalCooldownTime" && v === -1 ? ["the usual one", el("div.note", null, "inferred: the record has -1")] : [value(v), unit && " " + unit, field === "ablMaxRange" || field === "ablMinRange" ? el("span.note", null, ` (${+(v * 10).toFixed(1)} m)`) : ""], el("code.note", null, field)]),
        ...o.costs.map(c => ["cost", [c.amount ? `${c.amount} ${c.what}` : "", c.percent ? ` ${c.percent} % of the most ${c.what}` : "", c.when && el("div.note", null, c.when === "Else" ? "otherwise" : "if " + c.when)], el("span.note", null, `effect ${c.effect}, part ${c.sub}`)])], ".facts"),
        !o.costs.length && !o.facts.some(f => ["Force", "energy", "action points"].includes(f[0])) && el("p.note", null, "The record names no cost.")),
      el("section", null, el("h3", null, "Who has it"), w ? [w.packages.length ? el("ul.plain-list", null, w.packages.map(p => el("li", null, el("code", null, p)))) : el("p", null, "No list of abilities holds it."),
        w.npcs.total > 0 && el("details", { open: w.npcs.total <= 10 }, el("summary", null, plural(w.npcs.total, "character")), el("ul.plain-list", null, w.npcs.rows.map(([fqn, name]) => el("li", null, name && [el("strong", null, name), " "], el("code", null, fqn)))))] : el("p", null, "It is not in the catalogue."))),
    o.same_name.length > 0 && el("section", null, el("h3", null, "Other abilities of the same name"), el("p.note", null, "The game often has several records with one name. Number and record name tell them apart."), table(["Record", "Number", "Different from this one"], o.same_name.map(s => [link({ area: "abilities", q: where().q || "", ability: s.id }, s.fqn), el("code", null, s.id), s.differs.join(", ") || "nothing of what is compared"]))),
    o.more.length > 0 && el("details", null, el("summary", null, "Other fields of the record"), table(null, o.more.map(([k, v]) => [el("code", null, k), value(v)]), ".facts")),
  ];
}

function record(o) {
  const line = (label, xs) => xs.length > 0 && el("div", null, el("span.kind", null, label), " ", xs.map(([a, p], i) => [i ? "; " : "", el("strong", null, a), p && ` ${p}`]));
  return [el("p.note", null, "What the ability does by the client's record. The server's formula for damage and healing is not in it."), o.does.length ? o.does.map(e => el("section.does", null, el("h3", null, "Effect ", e.effect, " ", el("small", null, [e.lasts && `lasts ${seconds(e.lasts)}`, e.tick && `every ${seconds(e.tick)}`, e.hidden && "not shown to players"].filter(Boolean).join(" \u00b7 "))),
    e.sub.length ? e.sub.map(s => el("div.sub", null, el("b", null, "Part ", s.n), line("when", s.on), line("whom", s.to), line("if", s.if), line("sets", s.set), line("does", s.do))) : el("p.note", null, "nothing")))
    : el("p", null, "The record has no effects.")];
}
