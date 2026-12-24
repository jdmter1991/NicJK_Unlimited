// The user's collections, saved views and packages.
import { ask, bytes, el, Failed, few, fileName, fill, follow, go, later, link, plural, problem, put, say, table, where } from "./app.js";

const clean = s => s.toLowerCase().replace(/[^a-z0-9_]+/g, "_").replace(/^[^a-z]+/, "").slice(0, 48);

function dialog(title, body, button, work) {
  return new Promise(done => {
    const wrong = el("p.bad-text", { role: "alert" });
    const ok = el("button.main", { type: "submit" }, button);
    let result = false;
    const form = el("form", { method: "dialog", onsubmit: async e => {
      e.preventDefault();
      ok.disabled = true;
      wrong.textContent = "";
      try { result = await work(); d.close(); } catch (x) { wrong.textContent = x.message; }
      ok.disabled = false;
    } }, el("h2", null, title), body, wrong, el("div.actions", null, ok, el("button", { type: "button", onclick: () => d.close() }, "Cancel")));
    const d = el("dialog", { onclose: () => { d.remove(); done(result); } }, form);
    document.body.append(d);
    d.showModal();
  });
}

export async function collect(items, hint) {
  let have = [];
  try { have = (await ask("/api/collections")).collections.filter(c => !c.error); } catch (e) { say(e.message, true); return false; }
  const to = el("select", null, have.map(c => el("option", { value: c.name }, `${c.title} (${plural(c.items, "item")})`)), el("option", { value: "" }, "A new collection\u2026"));
  const title = el("input", { type: "text", value: hint ? hint.replace(/_/g, " ") : "", maxLength: 120 });
  const fresh = el("label", { hidden: have.length > 0 }, "Its title", title);
  to.addEventListener("change", () => { fresh.hidden = to.value !== ""; });
  return dialog("Add to a collection", [el("label", null, "Collection", to), fresh], "Add", async () => {
    const name = to.value || clean(title.value.trim().replace(/\s+/g, "_"));
    if (!name) throw new Error("The title needs at least one letter from a to z.");
    const c = await ask("/api/collections", { name, items, ...(to.value ? { add: true } : { title: title.value.trim() }) });
    say(`"${c.title}" now has ${plural(c.items.length, "item")}.`);
    return true;
  });
}

// asks for a name and what goes into the package, makes it, and shows what came out
export async function pack(items, hint) {
  const name = el("input", { type: "text", value: clean(hint || "my_effects"), maxLength: 48, spellcheck: false });
  const box = (text, on, note) => { const i = el("input", { type: "checkbox", checked: on }); return [i, el("label.check", null, i, " ", text, note && el("span.note", null, " ", note))]; };
  const [sounds, a] = box("with sounds", true, "(takes a minute longer; needs Durasteel Studio)"), [aliases, b] = box("with the short names of the collection", true, "(the game reads the short names of one package only)"),
    [source, c] = box("with the effects as the game has them", false, "(for tests)"), [many, d] = box("make it although it is that large", false);
  b.hidden = !items.some(i => "collection" in i);
  d.hidden = true;
  let job = null;
  const ok = await dialog("Make a package", [el("label", null, "Name", name), a, b, c, d, el("p.note", null, "The package holds data of the game. It is for this PC and must not be given away.")], "Make it", async () => {
    try {
      job = await ask("/api/export", { name: name.value.trim(), items, sounds: sounds.checked, aliases: aliases.checked, source: source.checked, many: many.checked });
    } catch (e) {
      if (e.code === "many") d.hidden = false;
      throw e;
    }
    return true;
  });
  if (!ok) return;
  try {
    const got = (await follow(job)).result;
    await dialog("The package is ready", made(got), "Good", async () => true);
  } catch (e) { say(e.message, true); }
  if (where().area === "collections") go({ made: String(Date.now()) }, true);
}

function made(r) {
  const c = r.counts, list = (title, xs, cls) => xs.length > 0 && el("details", { open: cls === "bad" }, el("summary" + (cls ? "." + cls : ""), null, title), el("ul", null, xs.map(x => el("li", null, x))));
  return [el("p", null, el("code.long", null, r.file), ` (${bytes(r.size)})`), el("p", null, `${plural(c.effects, "effect")}, ${c.with} more that they start, ${plural(c.materials, "material")}, ${plural(c.models, "model")}, ${plural(c.sounds, "sound")}, ${plural(c.files, "file")}. `,
    r.checked && el("strong.good", null, `Opened again and checked: every file it names is there${c.ran ? `, and ${plural(c.ran, "effect")} ran without an error` : ""}.`)),
    list(plural(r.missing.length, "thing") + " missing", r.missing, "bad"), list(plural(r.left_out.length, "effect") + " left out", r.left_out.map(x => `${x.path || x.key}: ${x.why}`), "bad"), list(plural(r.notes.length, "remark"), r.notes, ""),
    el("p.note", null, "To use it, copy the .pk3 into the game's folder yourself.")];
}

export function collections(main) {
  const side = el("section.side.pad", { "aria-label": "The library" }), detail = el("section.detail", { "aria-label": "The collection" });
  fill(main, el("div.split", null, side, detail));
  let shown;
  const list = () => later(side, () => ask("/api/collections"), o => [
    el("h2", null, "Collections"), o.collections.length ? el("div.entries", null, o.collections.map(c => el("div.entry" + (c.name === where().collection ? ".on" : ""), null, link({ area: "collections", collection: c.name }, c.title), c.error ? el("span.bad-text", null, c.error) : el("span.note", null, `${plural(c.items, "item")}, ${plural(c.effects, "effect")}`)))) : el("p.note", null, "None yet. Choose effects or an ability and add them to a collection."),
    el("div.actions", null, el("button", { onclick: () => fromSearch(list) }, "From a class or a search\u2026")),
    el("h2", null, "Saved views"), o.views.length ? el("div.entries", null, o.views.map(v => el("div.entry", null, el("a", { href: v.address }, v.title), el("button.plain", { title: "Remove it", onclick: () => ask("/api/views/" + v.name, undefined, "DELETE").then(list, e => say(e.message, true)) }, "Remove")))) : el("p.note", null, "None yet. \"Save this view\" keeps a search or an opened effect."),
    el("h2", null, "Packages"), o.exports.length ? el("div.entries", null, o.exports.map(x => el("div.entry", null, el("strong", null, x.name), el("span.note", null, `${plural(x.effects, "effect")}, ${bytes(x.size)}, ${x.made}`), el("code.long", null, x.file), x.missing > 0 && el("span.bad-text", null, plural(x.missing, "thing") + " missing")))) : el("p.note", null, "None yet."),
  ]);
  return { show(w) {
    const now = JSON.stringify([w.collection, w.made]);
    if (now === shown) return;
    shown = now;
    list();
    if (!w.collection) fill(detail, el("div.empty", null, el("h2", null, "No collection is open"), el("p", null, "A collection holds effects and abilities that belong together for you. It can be made into one package, in which each file is there once.")));
    else later(detail, () => ask("/api/collections/" + w.collection), c => open(c, detail, () => { shown = null; go({ collection: null }); }, list));
  } };
}

function fromSearch(done) {
  const kind = el("select", null, [["abilities", "all abilities that fit"], ["search", "all effects that fit"]].map(([v, t]) => el("option", { value: v }, t)));
  const words = el("input", { type: "text", placeholder: "class:sorcerer discipline:lightning", spellcheck: false }), title = el("input", { type: "text", maxLength: 120 });
  return dialog("A collection from a class or a search", [el("label", null, "Take", kind), el("label", null, "Words, as in the search", words), el("label", null, "Title of the collection", title)], "Make it", async () => {
    const name = clean(title.value.trim().replace(/\s+/g, "_"));
    if (!words.value.trim() || !name) throw new Error("It needs words and a title.");
    const c = await ask("/api/collections", { name, title: title.value.trim(), note: `${kind.selectedOptions[0].textContent}: ${words.value.trim()}`, items: [{ [kind.value]: words.value.trim() }] });
    say(`"${c.title}" has ${plural(c.items.length, "item")}.`);
    done();
    go({ area: "collections", collection: c.name });
    return true;
  });
}

const STATE = { same: "", changed: "the game has another version now", gone: "not in the game's files any more" };

let saving = Promise.resolve();

function open(c, place, gone, list) {
  let items = c.items.map(it => ({ ...it }));       // as the user wants them, also when a change was refused
  const choice = it => it.type === "effect" ? { effect: it.key, alias: it.alias || "", note: it.note || "" } : { ability: it.id, note: it.note || "" };
  const changed = el("span", null, c.changed);
  // One change after the other. The fields stay as they are, somebody may be writing in the next one; only a row less is drawn anew.
  const save = (more, less) => saving = saving.then(async () => {
    try {
      const got = await ask("/api/collections", { name: c.id, replace: true, items: items.map(choice), ...more });
      changed.textContent = got.changed;
      if (less) fill(place, open(got, place, gone, list));
      list();
    } catch (e) { say(e.message, true); }
  });
  const title = el("input.title", { type: "text", value: c.title, maxLength: 120, "aria-label": "Title", onchange: () => save({ title: title.value }) });
  const note = el("textarea", { value: c.note, rows: 2, maxLength: 2000, placeholder: "Notes", "aria-label": "Notes", onchange: () => save({ note: note.value }) });
  const total = new Set(items.flatMap(it => it.effects || [it.key])).size;
  const rows = items.slice(0, 500).map(it => {
    const alias = it.type === "effect" && el("input", { type: "text", value: it.alias || "", placeholder: "none", spellcheck: false, "aria-label": "Short name", onchange: () => { it.alias = alias.value.trim(); save({}); } });
    const text = el("input", { type: "text", value: it.note || "", "aria-label": "Note", onchange: () => { it.note = text.value; save({}); } });
    return [it.type === "effect" ? [link({ area: "effects", effect: it.key }, it.path ? fileName(it.path).replace(/\.fxspec$/, "") : it.key), el("div.note", null, it.path || "its path is not known: it cannot be packed")]
      : [link({ area: "abilities", ability: it.id }, it.fqn), el("div.note", null, `ability${it.name ? ` "${it.name}"` : ""}, ${plural(it.effects.length, "effect")}`)], STATE[it.state] && el("span.warn-text", null, STATE[it.state]), alias || "", text,
      el("button.plain", { onclick: () => { items = items.filter(x => x !== it); save({}, true); } }, "Take out")];
  });
  return [el("header.head", null, title, el("p", null, el("code", null, c.id), ` \u00b7 ${plural(items.length, "item")}, ${plural(total, "effect")} \u00b7 changed `, changed), note,
    el("div.actions", null, el("button.main", { disabled: !total, onclick: () => pack([{ collection: c.id }], c.id) }, "Make a package\u2026"), el("button", { onclick: async () => {
      if (await dialog("Remove this collection?", el("p", null, `"${c.title}" goes to the folder library/collections/removed, from where it can be taken back.`), "Remove", () => ask("/api/collections/" + c.id, undefined, "DELETE"))) { gone(); list(); }
    } }, "Remove\u2026"))),
    items.length ? table(["Effect or ability", "", "Short name in the game", "Note", ""], rows, ".items") : el("p", null, "It is empty."), few(rows, items.length, "item")];
}

// "Save this view": the address of what is open
export function saveView() {
  const title = el("input", { type: "text", maxLength: 120, value: document.querySelector(".detail h2.path")?.firstChild.textContent.split("/").pop().replace(/\.fxspec$/, "") || where().q || "" });
  return dialog("Save this view", el("label", null, "Its title", title), "Save", async () => {
    const name = clean(title.value.trim().replace(/\s+/g, "_"));
    if (!name) throw new Failed("The title needs at least one letter from a to z.");
    await ask("/api/views", { name, title: title.value.trim(), address: location.hash || "#area=effects" });
    say("Saved. It is listed under Collections.");
    return true;
  });
}
