// What all areas of the page share: making elements, asking the server, the address, jobs. Text from the game is only ever set as text.
import { effects } from "./browse.js";
import { abilities } from "./abilities.js";
import { collections, saveView } from "./library.js";
import { status } from "./status.js";
import { compare } from "./view.js";

// ---- elements ----
// el("div.row", {title: "..", onclick: f}, "text", child, [children])
export function el(tag, props, ...kids) {
  const [name, ...classes] = tag.split(".");
  const e = document.createElement(name || "div");
  if (classes.length) e.className = classes.join(" ");
  for (const [k, v] of Object.entries(props || {})) {
    if (v === undefined || v === null || v === false) continue;
    if (k.startsWith("on")) e.addEventListener(k.slice(2), v);
    else if (k in e && k !== "list" && k !== "role") e[k] = v;
    else e.setAttribute(k, v === true ? "" : v);
  }
  put(e, kids);
  return e;
}

export function put(e, ...kids) {
  for (const k of kids.flat(9)) if (k !== null && k !== undefined && k !== false && k !== "") e.append(k instanceof Node ? k : String(k));
  return e;
}

export function fill(e, ...kids) {
  e.replaceChildren();
  return put(e, ...kids);
}

export const plural = (n, one, many) => `${n.toLocaleString("en")} ${n === 1 ? one : many || one + "s"}`;
export const bytes = n => n < 1000 ? n + " bytes" : n < 1e6 ? (n / 1e3).toFixed(1) + " kB" : (n / 1e6).toFixed(1) + " MB";
export const seconds = n => +n.toFixed(3) + " s";
export const fileName = p => p.slice(p.lastIndexOf("/") + 1);
export const folder = p => p.slice(0, p.lastIndexOf("/") + 1).replace(/^\/art\/fx\/(fxspec|particles)\//, (m, k) => k === "fxspec" ? "" : "particles/");
export const quoted = s => /[\s:]/.test(s) || s.startsWith("-") ? `"${s}"` : s;

export function table(heads, rows, cls = "") {
  return el("table" + cls, null, heads && el("thead", null, el("tr", null, heads.map(h => el("th", { scope: "col" }, h)))),
    el("tbody", null, rows.map(r => r instanceof Node ? r : el("tr", null, r.map(c => el("td", null, c))))));
}

// a list that says how much of it is shown
export function few(rows, total, one, many) {
  return total > rows.length ? el("p.note", null, `The first ${rows.length} of ${plural(total, one, many)}.`) : null;
}

// ---- the server ----
export class Failed extends Error {
  constructor(text, status, code) { super(text); this.status = status; this.code = code; }
}

export async function ask(path, body, method) {
  let r;
  try {
    r = await fetch(path, body === undefined ? { method: method || "GET" } : { method: method || "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify(body) });
  } catch {
    throw new Failed("The workspace does not answer. Is it still running?", 0, "offline");
  }
  const o = await r.json().catch(() => ({ error: `The workspace gave no readable answer (${r.status}).` }));
  if (!r.ok) throw new Failed(o.error, r.status, o.code);
  return o;
}

export const query = o => new URLSearchParams(Object.entries(o).filter(([, v]) => v !== "" && v !== undefined && v !== null)).toString();

export function say(text, bad) {
  const t = el("div.toast" + (bad ? ".bad" : ""), null, el("span", null, text), el("button.plain", { title: "Close", onclick: () => t.remove() }, "\u00d7"));
  document.getElementById("toasts").append(t);
  setTimeout(() => t.remove(), bad ? 12000 : 5000);
}

// what went wrong, where the answer would have been
export function problem(e) {
  if (!(e instanceof Failed)) console.error(e);
  return el("div.problem", null, el("strong", null, e instanceof Failed ? "Not possible" : "An error in the page"), el("p", null, e.message));
}

// fills a place when the answer is there; an older answer never replaces a newer one
export async function later(place, work, show) {
  const mine = place.turn = (place.turn || 0) + 1;
  const wait = setTimeout(() => { if (place.turn === mine) fill(place, el("p.wait", null, "Reading\u2026")); }, 250);
  try {
    const o = await work();
    if (place.turn === mine) fill(place, show(o));
  } catch (e) {
    if (place.turn === mine) fill(place, problem(e));
  } finally {
    clearTimeout(wait);
  }
}

// ---- jobs ----
const running = new Map();

function drawJobs() {
  fill(document.getElementById("jobs"), [...running.values()].map(j => el("div.job", { title: j.text }, el("span", null, j.name), el("progress", { max: 1, value: j.part }),
    el("span.what", null, j.state === "waiting" ? "waits" : j.text), el("button.plain", { title: "Stop this", onclick: () => ask(`/api/job/${j.id}/cancel`, {}).catch(e => say(e.message, true)) }, "Stop"))));
}

export async function follow(job) {
  while (job.state === "waiting" || job.state === "running") {
    running.set(job.id, job);
    drawJobs();
    await new Promise(r => setTimeout(r, 400));
    try {
      job = await ask("/api/job/" + job.id);
    } catch (e) {
      running.delete(job.id);
      drawJobs();
      throw e;
    }
  }
  running.delete(job.id);
  drawJobs();
  if (job.state === "failed") throw new Failed(job.error, 500, "job");
  if (job.state === "cancelled") throw new Failed(`"${job.name}" was stopped.`, 0, "cancelled");
  return job;
}

export async function rebuild() {
  try {
    const job = await follow(await ask("/api/catalog", {}));
    say(`The catalogue is ready: ${job.result.items.toLocaleString("en")} files in ${job.result.seconds} s.`);
  } catch (e) {
    say(e.message, true);
  }
  show();
}

// ---- the address: #area=effects&q=..&effect=<key>&tab=.. ----
const AREAS = { effects: ["Effects", effects], abilities: ["Abilities", abilities], compare: ["Compare", compare], collections: ["Collections", collections], status: ["Status", status] };

export function where() {
  const w = Object.fromEntries(new URLSearchParams(location.hash.slice(1)));
  if (!(w.area in AREAS)) w.area = "ability" in w ? "abilities" : "collection" in w ? "collections" : "effects";
  return w;
}

// changes parts of the address; null takes one away. quiet: no new entry in the browser's history
export function go(change, quiet) {
  const w = { ...("area" in change ? {} : where()), ...change };
  for (const k of Object.keys(w)) if (w[k] === null || w[k] === "" || w[k] === undefined) delete w[k];
  const hash = "#" + new URLSearchParams(w);
  if (hash === location.hash) return;
  if (quiet) history.replaceState(null, "", hash); else history.pushState(null, "", hash);
  show();
}

export const link = (change, ...kids) => {
  const hash = "#" + new URLSearchParams(change);
  return el("a", { href: hash }, ...kids);
};

let current = null;
function show() {
  const w = where();
  const main = document.getElementById("main");
  if (!current || current.area !== w.area) {
    current = { area: w.area, ...AREAS[w.area][1](main) };
    document.title = AREAS[w.area][0] + " - SWTOR workspace";
  }
  for (const a of document.querySelectorAll("#areas a")) a.dataset.area === w.area ? a.setAttribute("aria-current", "page") : a.removeAttribute("aria-current");
  current.show(w);
}

fill(document.getElementById("areas"), Object.entries(AREAS).map(([k, [name]]) => { const a = link({ area: k }, name); a.dataset.area = k; return a; }), el("button.plain", { onclick: saveView }, "Save this view\u2026"));
addEventListener("hashchange", show);
addEventListener("keydown", e => {
  if (e.key === "/" && !/^(INPUT|TEXTAREA|SELECT)$/.test(document.activeElement.tagName) && !document.querySelector("dialog[open]")) {
    e.preventDefault();
    document.querySelector("input[type=search]")?.focus();
  }
});

async function start() {
  show();
  try {
    const s = await ask("/api/status");
    if (s.catalog.state === "old") say(`These have changed since the catalogue was made: ${s.catalog.changed.join(", ")}. "Status" makes it anew.`);
    for (const j of s.jobs) follow(j).then(() => { if (j.name === "catalogue") { current = null; show(); } }, e => say(e.message, true));
  } catch (e) { say(e.message, true); }
}
start();
