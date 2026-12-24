// What the workspace has, what is switched off and why, and what can be made anew.
import { ask, el, fill, later, rebuild, table } from "./app.js";

const NAMES = { index: "Index of the effects", problems: "Compiled effects", draws: "Run over all effects", abilities: "Abilities", styles: "Names of classes", users: "Scenes and objects", maps: "Extracted maps", loose: "Loose effects", assets: "The installed game",
  durasteel: "Durasteel Studio", tool: "swfx_tool", ability_tool: "Reader of records", rules: "Rules of .ability files", abilities_folder: "The game's own powers" };
const STATE = { ready: "ready", old: "older than what it is made from", none: "not made yet" };

export function status(main) {
  const page = el("section.detail.page", { "aria-label": "Status" });
  fill(main, page);
  return { show() {
    later(page, () => ask("/api/status"), s => {
      const c = s.catalog;
      return [el("h2", null, "The catalogue"), el("p", null, "It is ", el("strong", null, STATE[c.state]), c.changed?.length ? `: ${c.changed.map(x => NAMES[x]).join(", ")} changed` : "", ". It holds nothing of its own: it can be made anew at any time, in about a minute."),
        c.state !== "none" && table(null, [["Made", `${c.made}, in ${c.seconds} s`], ["Files", `${(c.counts.fxspec || 0).toLocaleString("en")} effects and ${(c.counts.prt || 0).toLocaleString("en")} particles`], ["Abilities", c.counts.abilities.toLocaleString("en")], ["Build of the game in the index", el("code", null, c.build)],
          ["Build that is installed", c.installed ? [el("code", null, c.installed), c.installed === c.build ? " the same" : el("span.warn-text", null, " another one: the index should be made anew")] : "not known"], ["Records of abilities from", c.abilities_build || "not known"], ["Last run over all effects", [c.run_day || "none", c.run_old && el("span.warn-text", null, " swfx_tool has been built again since: \"Drew nothing\" and \"Over a limit\" may be over")]]], ".facts"),
        el("div.actions", null, el("button.main", { onclick: e => { e.target.disabled = true; rebuild(); } }, "Make the catalogue anew")),
        el("h2", null, "What it is made from"), el("p.note", null, `Named in workspace.json in ${s.work}. What is missing switches one thing off.`),
        table(["", "", "What works with it"], s.parts.map(p => [el("strong", null, NAMES[p.name] || p.name), p.on ? el("span.good", null, "there") : el("span.warn-text", null, p.why), p.what]), ".facts"),
        s.unknown.length > 0 && el("p.warn-text", null, "workspace.json has names that nothing here reads: " + s.unknown.join(", "))];
    });
  } };
}
