// The effects: search and filters on the left, one effect on the right.
import { ask, el, fill, fileName, few, folder, go, later, plural, put, query, quoted, say, where, bytes } from "./app.js";
import { effect } from "./inspect.js";
import { collect, pack } from "./library.js";
import { KINDS, STATUS, USE, states, uses } from "./words.js";

const PAGE = 200;
const HELP = [
  ["dark_blast", "words of the path, the name inside the file, or the key; all of them must fit"],
  ["ability:force_storm", "played by an ability with this in its record name"],
  ["16141076070064623904", "played by the ability with this number"],
  ["class:sorcerer  discipline:lightning", "played by an ability of this class or discipline"],
  ["npc:malgus", "played by an ability that this character has"],
  ["map:korriban  scene:thanaton  object:dyn", "placed in a map, named by a scene or another object"],
  ["material:glow_basic  model:ring  sound:storm", "uses it itself or through what it starts"],
  ["bone:vfx_aim01  part:projector  animation:cast", "a bone it asks for, a kind of part, an animation it is played with"],
  ["uses:si_storm  by:si_storm", "starts such an effect or particle, or is started by one"],
  ["use:boss  only:cinematic", "one of its uses, or its only use"],
  ["status:missing  status:unlinked  status:nothing", "what is wrong with it"],
  ["-use:npc  \"two words\"", "a minus takes away, quotes hold words together"],
];
const QUICK = [["only:cinematic", "Cinematic only"], ["status:unlinked", "Nobody names it"], ["status:missing", "File missing"], ["status:nothing", "Drew nothing"], ["status:nopath", "Path not known"]];

// the words of a search, with quotes kept
export const split = q => q.match(/-?(?:[A-Za-z]+:)?(?:"[^"]*"|\S+)/g) || [];

export function toggle(q, term) {
  const all = split(q);
  const at = all.indexOf(term);
  if (at >= 0) all.splice(at, 1); else all.push(term);
  return all.join(" ");
}

// A search box with its words, quick filters and lists to choose from. kinds: the lists; quick: [term, label]
export function searchBox(name, hint, quick, kinds, help, change) {
  const input = el("input", { type: "search", placeholder: hint, spellcheck: false, autocomplete: "off", "aria-label": name });
  let timer = 0;
  input.addEventListener("input", () => { clearTimeout(timer); timer = setTimeout(() => change(input.value.trim()), 220); });
  input.addEventListener("keydown", e => { if (e.key === "Enter") { clearTimeout(timer); change(input.value.trim()); } });
  const chips = quick.map(([term, label]) => el("button.chip", { onclick: () => change(toggle(input.value, term)), title: term, "aria-pressed": "false" }, label));
  const kind = el("select", { "aria-label": "Filter by" }, el("option", { value: "" }, "Filter by\u2026"), kinds.map(k => el("option", { value: k }, KINDS[k])));
  const value = el("input", { type: "text", placeholder: "type to find\u2026", spellcheck: false, autocomplete: "off", disabled: true, "aria-label": "Value of the filter" });
  const found = el("div.choices", { hidden: true });
  let quiet = false;
  const lookup = async () => {
    if (!kind.value) { found.hidden = true; return; }
    const mine = found.turn = (found.turn || 0) + 1;
    try {
      const o = await ask("/api/facets?" + query({ kind: kind.value, q: value.value }));
      if (found.turn !== mine) return;
      const k = kind.value;
      fill(found, o.rows.length ? o.rows.map(([, shown, n]) => el("button", { onclick: () => { found.hidden = true; value.value = ""; change(toggle(input.value, term(k, shown))); } }, el("span", null, shown), el("small", null, n.toLocaleString("en")))) : el("p.note", null, "Nothing fits."),
        few(o.rows, o.total, "value"));
      found.hidden = false;
    } catch (e) { fill(found, el("p.note", null, e.message)); found.hidden = false; }
  };
  kind.addEventListener("change", () => { value.disabled = !kind.value; value.value = ""; quiet = true; value.focus(); quiet = false; lookup(); });
  value.addEventListener("input", () => { clearTimeout(timer); timer = setTimeout(lookup, 150); });
  value.addEventListener("focus", () => { if (!quiet && found.hidden) lookup(); });
  const box = el("div.search", null, input, el("div.chips", null, chips), el("div.pick", null, kind, value, found),
    el("details.help", null, el("summary", null, "What can be typed here"), el("dl", null, help.map(([a, b]) => [el("dt", null, a), el("dd", null, b)]))));
  document.addEventListener("click", e => { if (!e.target.closest(".pick")) found.hidden = true; });
  document.addEventListener("keydown", e => { if (e.key === "Escape") found.hidden = true; });
  return { box, set(q) {
    if (document.activeElement !== input) input.value = q;
    else if (input.value.trim() !== q) input.value = q;
    const all = split(q);
    chips.forEach((c, i) => c.setAttribute("aria-pressed", all.includes(quick[i][0])));
  } };
}

const term = (kind, shown) => `${kind}:${quoted((shown.split('"').sort((a, b) => b.length - a.length)[0]).toLowerCase().trim())}`;

// "Make a package" of everything that the words find; what: "search" for effects, "abilities" for what abilities play
export function packAll(what) {
  return el("button", { hidden: true, title: "Everything that these words find, in one package", onclick: () => pack([{ [what]: where().q }], where().q.replace(/[a-z]+:/gi, "")) }, "Make a package\u2026");
}

// A list that gets longer at its end; row(r) makes an element with data-id. Arrow keys go through it. button: takes everything that was found
export function rowList(fetchRows, row, open, button) {
  const list = el("div.rows", { tabIndex: 0, role: "listbox" });
  const head = el("div.count", { role: "status" });
  let state = { turn: 0, got: 0, total: 0, busy: false };
  async function more() {
    const s = state;
    if (s.busy || (s.got && s.got >= s.total)) return;
    s.busy = true;
    try {
      const o = await fetchRows(s.got, PAGE);
      if (s !== state) return;
      if (!s.got) { fill(list); list.scrollTop = 0; }
      s.total = o.total;
      s.got += o.rows.length;
      put(list, o.rows.map(row));
      button.hidden = !o.total || !where().q || where().kind === "prt";
      head.textContent = o.total ? `${o.total.toLocaleString("en")} found in ${Math.round(o.ms)} ms` : "Nothing fits these words";
      mark(s.chosen);
      if (s.got === o.rows.length) list.querySelector("[aria-selected=true]")?.scrollIntoView({ block: "nearest" });
    } catch (e) {
      if (s !== state) return;
      s.total = s.got;
      button.hidden = true;
      if (!s.got) fill(list);
      head.textContent = "";
      put(head, el("span.bad", null, e.message));
    } finally {
      s.busy = false;
    }
  }
  function mark(id) {
    state.chosen = id;
    for (const r of list.children) r.setAttribute("aria-selected", r.dataset.id === id);
  }
  list.addEventListener("scroll", () => { if (list.scrollTop + list.clientHeight > list.scrollHeight - 600) more(); });
  list.addEventListener("click", e => { const r = e.target.closest("[data-id]"); if (r && !e.target.closest("input, label")) open(r.dataset.id); });
  list.addEventListener("keydown", e => {
    const step = { ArrowDown: 1, ArrowUp: -1 }[e.key];
    if (!step || e.target !== list) return;
    e.preventDefault();
    const all = [...list.children];
    const r = all[Math.max(0, Math.min(all.length - 1, all.findIndex(x => x.dataset.id === state.chosen) + step))];
    if (r) { open(r.dataset.id); r.scrollIntoView({ block: "nearest" }); }
  });
  return { list, head, mark, load() { const chosen = state.chosen; state = { turn: 0, got: 0, total: 0, busy: false, chosen }; more(); } };
}

export function effects(main) {
  const chosen = new Map();
  let shown = null, key = null, tab = null;
  const bar = el("div.chosen", { hidden: true });
  const drawChosen = () => {
    bar.hidden = !chosen.size;
    fill(bar, el("span", null, plural(chosen.size, "effect") + " chosen"), el("button", { onclick: () => collect([...chosen.keys()].map(k => ({ effect: k })), "").then(ok => { if (ok) clear(); }) }, "Add to a collection\u2026"), el("button.plain", { onclick: () => clear() }, "None"));
  };
  const clear = () => { chosen.clear(); for (const c of rows.list.querySelectorAll("input:checked")) c.checked = false; drawChosen(); };
  const row = ([k, kind, path, name, use, sure, support, fx, abl, obj, map]) => {
    const box = kind === "fxspec" && el("label.tick", { title: "Choose it for a collection" }, el("input", { type: "checkbox", checked: chosen.has(k), "aria-label": "Choose " + (path || k), onchange: e => { if (e.target.checked) chosen.set(k, path); else chosen.delete(k); drawChosen(); } }));
    const by = [[fx, "file"], [abl, "ability", "abilities"], [obj, "object"], [map, "place in maps", "places in maps"]].filter(([n]) => n).map(([n, one, many]) => plural(n, one, many));
    return el("div.row", { role: "option", "data-id": k }, box || el("span.tick"), el("div.what", null, el("div.name", null, path ? fileName(path).replace(/\.fxspec$/, "") : k),
      el("div.under", { title: path || "" }, path ? folder(path) || "in the main folder" : name ? `path not known; inside it is called ${name}` : "path not known"),
      el("div.tags", null, uses(use, sure), states(support & ~128))), el("div.by", null, by.map(x => el("div", null, x))));
  };
  const packIt = packAll("search");
  const rows = rowList((from, n) => ask("/api/search?" + query({ q: where().q || "", kind: where().kind || "fxspec", sort: where().sort || "", from, n })), row, k => go({ effect: k }), packIt);
  const box = searchBox("Search effects", "Search: words, or a filter such as class:sorcerer", [...USE.map(([k, , name]) => ["use:" + k, name]), ...QUICK], ["class", "discipline", "map", "scene", "object", "bone", "material", "model", "sound", "part", "type", "condition", "problem"], HELP,
    q => go({ q }, true));
  const kind = el("select", { "aria-label": "What to list", onchange: () => go({ kind: kind.value === "fxspec" ? null : kind.value }, true) }, [["fxspec", "Effects"], ["prt", "Particles"], ["all", "Both"]].map(([v, t]) => el("option", { value: v }, t)));
  const sort = el("select", { "aria-label": "Order", onchange: () => go({ sort: sort.value }, true) }, [["", "Best match first"], ["uses", "Most used first"], ["size", "Largest first"]].map(([v, t]) => el("option", { value: v }, t)));
  const detail = el("section.detail", { "aria-label": "The effect" });
  fill(main, el("div.split", null, el("section.side", { "aria-label": "Search" }, box.box, el("div.bar", null, rows.head, kind, sort, packIt), rows.list, bar), detail));
  return { show(w) {
    const search = JSON.stringify([w.q, w.kind, w.sort]);
    box.set(w.q || "");
    kind.value = w.kind || "fxspec";
    sort.value = w.sort || "";
    rows.mark(w.effect);
    if (search !== shown) { shown = search; rows.load(); }
    if (w.effect !== key || w.tab !== tab || !detail.childNodes.length) {
      if (!w.effect) fill(detail, el("div.empty", null, el("h2", null, "Nothing is chosen"), el("p", null, "Search on the left and choose an effect. Its parts, its files and everything that names it are shown here."), el("p.note", null, "The key / goes to the search, the arrow keys go through the list.")));
      else effect(detail, w.effect, w.tab || "overview", w.effect !== key);
      key = w.effect;
      tab = w.tab;
    }
  } };
}
