// The names of what the catalogue counts, and why we say so.
import { el } from "./app.js";

export const USE = [["player", 1, "Player"], ["npc", 2, "NPC"], ["companion", 4, "Companion"], ["boss", 8, "Boss"], ["environment", 16, "Environment"], ["cinematic", 32, "Cinematic"]];
export const STATUS = [
  ["damaged", 64, "bad", "Damaged", "The file cannot be read"],
  ["missing", 2, "bad", "File missing", "It, or something it starts, names a file that is not in the archives"],
  ["problem", 4, "warn", "Value not read", "The engine could not read one of its values"],
  ["unplayed", 8, "warn", "Part not played", "It has a part that the engine does not play"],
  ["nothing", 16, "warn", "Drew nothing", "Nothing was seen in the last run over all effects"],
  ["limit", 32, "warn", "Over a limit", "It passed a limit of the engine in the last run"],
  ["nopath", 128, "plain", "Path not known", "The archives hold only the number of its path"],
  ["unlinked", 256, "plain", "Nobody names it", "No effect, ability, object or known map names it"],
];

// What it is used for: filled = a record, an object or a map says so; outlined = only words of a name or a path do.
export function uses(use, sure) {
  const out = USE.filter(([, bit]) => use & bit).map(([, bit, name]) => el("span.tag.use" + (sure & bit ? "" : ".guess"), { title: sure & bit ? `${name}: named by a record, an object or a map` : `${name}: only by the words of a name or a path` }, name));
  return out.length ? out : [el("span.tag.use.none", { title: "No record, object or map says what it is for" }, "Use not known")];
}

export const states = support => STATUS.filter(([, bit]) => support & bit).map(([, , cls, name, why]) => el("span.tag." + cls, { title: why }, name));

export const KINDS = { class: "Class", discipline: "Discipline", bone: "Bone", material: "Texture", model: "Model", sound: "Sound event", part: "Kind of part", type: "Kind of particle", owner: "Owner of a part",
  condition: "Start condition", map: "Map", scene: "Scene", object: "Object", script: "Script", problem: "Remark" };

export const PARTS = { master: "whole effect", group: "group", emitter: "emitter", model: "model", light: "light", zap: "arc", projector: "projector", sound3d: "sound", sound: "sound", transformer: "change",
  mover: "mover", follower: "follower", shake: "camera shake" };
