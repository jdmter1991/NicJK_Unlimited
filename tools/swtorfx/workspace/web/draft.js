// A draft of an .ability file from a record: what the record says is filled in, what is open is named, and the text is checked while one writes.
import { ask, el, fill, later, plural, problem, put, say } from "./app.js";

let rules = null;

export async function drafts(place, o) {
  if (place.draftOf === o.id && place.querySelector(".draft")) return;
  place.draftOf = o.id;
  await later(place, async () => { rules = rules || await ask("/api/rules"); return true; }, () => form(o));
}

function form(o) {
  const id = el("input", { type: "text", value: ("swtor_" + o.fqn.split(".").pop()).toLowerCase().replace(/[^a-z0-9_]+/g, "_").slice(0, 47), spellcheck: false, "aria-label": "Id of the power" });
  const values = {};                                // key -> [value, origin, why], only what the user has changed
  let visual = null, last = null, timer = 0;
  const left = el("div"), right = el("div.draft-text"), save = el("button", { disabled: true, onclick: () => store() }, "Save to the library");
  const add = el("select", { "aria-label": "Add a key", onchange: () => { if (add.value) { values[add.value] = ["", "nicjk", ""]; add.value = ""; draw(); } } });
  const body = () => ({ record: o.id, id: id.value.trim(), values, ...(visual ? { visual } : {}) });
  const field = k => rules.fields.find(f => f.key === k);

  async function check() {
    const mine = left.turn = (left.turn || 0) + 1;
    try {
      const got = await ask("/api/ability/draft", body());
      if (left.turn !== mine) return;
      const first = !last;
      last = got;
      if (first) { visual = { ...got.visual }; draw(); }
      save.disabled = got.errors.length > 0;
      fill(right, el("p", null, got.complete ? el("strong.good", null, "Complete by the rules that this page knows.") : got.errors.length ? el("strong.bad", null, "Not right yet.") : el("strong", null, plural(got.open.length, "value") + " still open.")),
        got.errors.length + got.warnings.length > 0 && el("ul.warnings", null, got.errors.map(e => el("li.error", null, e)), got.warnings.map(w => el("li.warning", null, w))), el("pre.code", null, got.text),
        got.notes.length > 0 && el("details", null, el("summary", null, plural(got.notes.length, "remark")), el("ul", null, got.notes.map(n => el("li", null, n)))));
      for (const r of left.querySelectorAll("[data-key]")) r.classList.toggle("open", got.open.some(x => x.key === r.dataset.key) && !values[r.dataset.key]);
    } catch (e) {
      if (left.turn === mine) { save.disabled = true; fill(right, problem(e)); }
    }
  }
  const soon = () => { clearTimeout(timer); timer = setTimeout(check, 300); };
  id.addEventListener("input", soon);

  function draw() {
    const had = Object.fromEntries(last.values.map(v => [v.key, v]));
    const open = Object.fromEntries(last.open.map(x => [x.key, x.why]));
    const keys = rules.fields.map(f => f.key).filter(k => k !== "visual" && (k in had || k in open || k in values));
    fill(left, el("p.note", null, "Filled in is what the record says. Damage and healing never come from it: the client has no formula. A key without a value is left out."),
      el("table.keys", null, el("thead", null, el("tr", null, ["Key", "Value", "Comes from", "Why"].map(h => el("th", null, h)))), el("tbody", null, keys.map(k => line(field(k), had[k], open[k])))),
      fill(add, el("option", { value: "" }, "Add a key\u2026"), rules.fields.filter(f => f.key !== "visual" && !keys.includes(f.key)).map(f => el("option", { value: f.key }, f.key))),
      el("h3", null, "What is seen"), look());
  }

  function line(f, had, why) {
    const v = values[f.key] || (had ? [had.value, had.mark, had.why] : ["", f.rule ? "nicjk" : "", ""]);
    const input = f.type === "NAME" ? el("select", null, el("option", { value: "" }, "\u2013"), f.names.map(n => el("option", { value: n }, n))) : el("input", { type: "text", spellcheck: false, placeholder: f.type === "BITS" ? f.names.join(" ") : f.type === "STRING" ? "" : `${f.least} to ${f.most}` });
    input.value = v[0];
    const mark = f.rule && el("select", null, [...rules.marks, ...(v[1].startsWith("src:") ? [v[1]] : [])].map(m => el("option", { value: m }, m)));
    if (mark) mark.value = v[1] || "nicjk";
    const note = el("input", { type: "text", value: v[2], placeholder: "a remark for the file" });
    input.setAttribute("aria-label", f.key);
    note.setAttribute("aria-label", "Remark for " + f.key);
    if (mark) mark.setAttribute("aria-label", "Where " + f.key + " comes from");
    const changed = own => { if (own && mark && !values[f.key] && had) mark.value = "nicjk"; values[f.key] = [input.value, mark ? mark.value : "", note.value]; soon(); };
    input.addEventListener("input", () => changed(true));
    for (const x of [mark, note]) if (x) x.addEventListener("input", () => changed(false));
    return el("tr", { "data-key": f.key }, el("td", null, el("code", null, f.key)), el("td", null, input), el("td", null, mark || el("span.note", null, "\u2013")), el("td", null, note, why && el("div.note", null, why)));
  }

  function look() {
    const names = [...new Set(last.choices.map(c => c.path))];
    const list = el("datalist", { id: "effects-of-it" }, names.map(n => el("option", { value: n })));
    const rows = rules.slots.map(s => { const i = el("input.wide", { type: "text", spellcheck: false, "aria-label": s }); i.setAttribute("list", "effects-of-it"); i.value = visual[s] || ""; i.addEventListener("input", () => { visual[s] = i.value.trim(); soon(); }); return el("tr", null, el("td", null, el("code", null, s)), el("td", null, i)); });
    const moves = el("select", { "aria-label": "What moves the projectile" }, [["", "\u2013"], ...rules.moves.map(m => [m, m === "self" ? "self: the effect flies by itself" : m === "host" ? "host: the game carries it" : m === "both" ? "both: the game carries it and its target's side" : m])].map(([v, t]) => el("option", { value: v }, t)));
    moves.value = visual.moves || "";
    moves.addEventListener("input", () => { visual.moves = moves.value; soon(); });
    return [list, el("table.keys", null, el("tbody", null, rows, el("tr", null, el("td", null, el("code", null, "moves")), el("td", null, moves))))];
  }

  async function store() {
    try {
      const got = await ask("/api/ability/draft/save", body());
      say(`Saved as ${got.file}.` + (got.complete ? " The last word has \"expforce validate\" in the game." : " It ends in .txt because values are open: the game does not read it."));
    } catch (e) { say(e.message, true); }
  }
  check();
  return el("div.draft", null, el("div.bar", null, el("label", null, "Id ", id), add, save), el("div.columns.wide-left", null, left, right));
}
