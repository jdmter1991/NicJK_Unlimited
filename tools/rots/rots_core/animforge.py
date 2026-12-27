"""Build the offline JA_AnimForge picker from a local JA base and supplied ROTS motion."""
import argparse
import base64
import csv
import json
import re
from pathlib import Path

import numpy as np
from . import forge_roles, ban, bnm, ghoul2, ja, ja_emitter, ja_review, native, scene
from .audit_md import frames
from .game import Game
from .ja_library import sha, as_json


def resource(out, key, value):
    data = json.dumps([key, value], ensure_ascii=True, separators=(",", ":"), allow_nan=False)
    (out / (key + ".js")).write_text("forgeLoad(..."+data+");\n", encoding="ascii")


class Library(scene.Originals):
    """Use the exact binding and full source path chosen by the inventory, including NPCs."""
    def __init__(self, game, rows):
        super().__init__(game)
        self.records = {}
        self.meshes = {}
        self.pairs = {}
        for path in game.names("*.ban"):
            body = path.split("\\")[-1][:-4]
            table = ban.BindingFile(game.read(path), path)
            for name, binding in zip(table.resolve(self.keys), table.records):
                if name:
                    self.records.setdefault((body, name.lower()), binding)
        for row in rows:
            self.pairs[row["measured_binding"]] = row["measured_body"]

    def _body(self, name):
        if name not in self.meshes:
            path = self.pairs[name]
            mesh = native.msh.MeshFile(self.game.read(path), path).models[0]
            self.meshes[name] = mesh, ja.Skeleton(mesh.bones)
        return *self.meshes[name], {}, {}

    def _pose(self, name, clip):
        _, skeleton, _, _ = self._body(name)
        data = self.game.read(clip)
        return ja.Pose(skeleton, bnm.Animation(data, clip), self.names,
                       binding=self.records[name, clip.lower()])

    def appearance(self, name):
        mesh, skeleton, _, _ = self._body(name)
        folder = self.pairs[name].rsplit("\\", 1)[0]
        materials = native.Materials(self.game)
        entries, pictures = [], {}
        for part in mesh.meshes:
            for group in part.groups:
                if part.is_shadow or not len(group.triangles()):
                    continue
                layers = [layer for layer in group.layers if layer.texture]
                texture = native._resource(folder, layers[0].texture) if layers else None
                if texture and self.game.has(texture):
                    if texture not in pictures:
                        pictures[texture] = "data:image/png;base64," + base64.b64encode(self.texture(texture)).decode()
                else:
                    texture = None
                entries.append((part.name, texture, bool(texture and materials._has_holes(texture, group, layers)),
                                native._group_part(group, range(len(skeleton)))))
        blob = scene._model(name, entries, skeleton.names, skeleton.parents, scene.coords.points(skeleton.bind[:, 3, :3]))
        return dict(body=ja_review.encode(blob), pictures=pictures)


def originals(game, inventory, out, *, subset=None):
    with inventory.open(encoding="utf-8-sig", newline="") as stream:
        rows = list(csv.DictReader(stream))
    library = Library(game, rows)
    models, catalog = {}, []
    for i, row in enumerate(rows):
        if subset is not None and i not in subset:
            continue
        actor = row["measured_binding"]
        if actor not in models:
            models[actor] = "native_" + actor
            resource(out, models[actor], library.appearance(actor))
        key = "r" + str(i)
        path = row["path"]
        if sha(game.read(path)) != row["sha256"]:
            raise ValueError("Inventory source changed " + path)
        clip = library.clip(actor, path)
        size = int.from_bytes(clip[:4], "little")
        header = json.loads(clip[4:size+4])
        if header["frames"] != int(row["ticks"]):
            raise ValueError("Incomplete motion " + path)
        resource(out, key, ja_review.encode(clip))
        item = {k: row[k] for k in ("clip", "path", "folder", "tags", "sha256", "roles", "sequences", "bound_bodies")}
        item.update(key=key, model=models[actor], actor=actor, frames=header["frames"],
                    seconds=header["seconds"], paired=row["paired_channel"]=="True")
        catalog.append(item)
        if i % 250 == 0:
            print("Source", i, flush=True)
    return catalog


def targets(base, review, out):
    book = json.loads((review/"catalog.json").read_text(encoding="utf-8-sig"))
    material = json.loads((review/"material.json").read_text(encoding="utf-8-sig"))
    slots = {s["id"]: s for s in book["slots"]}
    humanoid = base.humanoid()
    saber = ja_emitter.Single(base, humanoid)
    if book["saber"] != saber.info:
        raise ValueError("Emitter differs from this review")
    for name, body in dict(kyle=material["body"], **material["bodies"]).items():
        resource(out, "ja_"+name, dict(body=body, pictures=material["pictures"] if name=="kyle" else {}))
    model = ghoul2.ModelFile(base.read("models/players/kyle/model.glm"))
    still = np.repeat(np.eye(3, 4)[None], len(humanoid.names), 0)
    hilts = {hand: ghoul2.bolt_matrix(next(s.lods[0] for s in model.surfaces if s.name == f"*{hand}_hand"), still)
             for hand in ("l", "r")}
    names = {1:"Fast",2:"Medium",3:"Strong",4:"Desann",5:"Tavion",6:"Dual",7:"Staff"}
    all_slots = []
    stock = ja.read_animations(base.text(ja.HUMANOID + "animation.cfg"))
    extra = {}
    if base.nicjk:
        import zipfile
        from .ja_library import NICJK
        with zipfile.ZipFile(base.nicjk) as package:
            paths = {p.lower(): p for p in package.namelist()}
            full = ja.read_animations(package.read(paths[NICJK+"animation.cfg"]).decode("latin1"))
            extended = ghoul2.SkeletonFile.read(package.read(paths[NICJK+"_humanoid.gla"]))
        extra = {k:v for k,v in full.items() if k not in stock}
        if extended.names != humanoid.file.names or not all(full.get(k)==v for k,v in stock.items()):
            raise ValueError("Unexpected NicJK animation prefix")
        stock.update(extra)
    for i, (name, spec) in enumerate(stock.items()):
        rig = extended if name in extra else humanoid.file
        if spec[1] < 1 or not spec[3] or spec[0] < 0 or spec[0] + spec[1] > len(rig.packed):
            raise ValueError("Invalid JA span " + name)
        match = re.match(r"BOTH_[ASTBRD]([1-7])_", name)
        style = int(match[1]) if match else 0
        cut = bool(re.fullmatch(r"BOTH_A[1-7]_[A-Z_]{5}",name))
        slot = slots.get(name)
        clock = "Nominal"
        ms = max(1, round(1000 * spec[1] / abs(spec[3])))
        if slot:
            ms = slot["times"][name]
            clock = "JA attack"
        elif cut:
            ms = ja_review.timing(spec,name,style)
            clock = "JA attack"
        key = "j"+str(i)
        pose = rig.final(frames(spec))
        if len(pose) == 1:
            pose = np.repeat(pose, 2, axis=0)
        resource(out,key,ja_review.motion(name,humanoid,hilts,pose,ms,left=(style==6 or (not cut and "Dual" in forge_roles.classify(name)["styles"])),saber=saber))
        picks = []
        if slot:
            for j, c in enumerate(slot["candidates"]):
                ref = key+"p"+str(j)
                resource(out,ref,material["clips"][c["id"]])
                picks.append(dict(key=ref,id=c["id"],source=c["source"],first=c["first"],last=c["last"],
                                  path=c["path"],sha=c["packedSha256"],role=c["role"],eligible=c["eligible"]))
        all_slots.append(dict(key=key,name=name,style=names.get(style,"Other"),cut=cut,frames=spec[1],
                              first=spec[0],fps=spec[3],ms=ms,clock=clock,picks=picks,nicjk=name in extra,
                              description=slot["direction"] if slot else name,reason=slot["reason"] if slot else ""))
    return all_slots


def build(args):
    out=args.output
    out.mkdir(exist_ok=True,parents=True)
    data=out/"ForgeData"
    data.mkdir(exist_ok=True)
    if args.part in ("all","rots"):
        source=Game(str(args.extracted), str(args.cache) if args.cache else None)
        try:
            rows=originals(source,args.inventory,data)
            (out/"originals.json").write_text(as_json(rows),encoding="utf-8")
            print("Full ROTS clips",len(rows),flush=True)
        finally:
            source.close()
    if args.part in ("all","ja"):
        base=ja.JaBase(str(args.base))
        try:
            slots=targets(base,args.review,data)
            (out/"slots.json").write_text(as_json(slots),encoding="utf-8")
            print("JA targets",len(slots),flush=True)
        finally:
            base.close()
    if args.part in ("all","motion"):
        base = ja.JaBase(str(args.base))
        source = Game(str(args.extracted), str(args.cache) if args.cache else None)
        try:
            choreography(base,args.review,out,game=source, fresh=args.part == "all")
        finally:
            source.close()
            base.close()
    if args.part in ("all","extra"):
        base = ja.JaBase(str(args.base))
        source = Game(str(args.extracted), str(args.cache) if args.cache else None)
        try:
            extend(source,base,out)
        finally:
            source.close()
            base.close()
    if args.part in ("all","fidelity"):
        from . import ja_fidelity
        base = ja.JaBase(str(args.base))
        source = Game(str(args.extracted), str(args.cache) if args.cache else None)
        try:
            ja_fidelity.rebuild(source, base, out)
        finally:
            source.close()
            base.close()
    if args.part in ("all","page"):
        page(out)


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    for key in ("extracted","base","inventory","review","output"):
        parser.add_argument(key,type=Path)
    parser.add_argument("--part",choices=("all","rots","ja","motion","extra","fidelity","page"),default="all")
    parser.add_argument("--cache",type=Path)
    build(parser.parse_args())


def choreography(base, review, out, *, game=None, poses=None, fresh=False):
    """Route complete JA attacks and uncut donors without sharing a clock."""
    data = out/"ForgeData"
    slots = json.loads((out/"slots.json").read_text(encoding="utf-8"))
    catalog = json.loads((review/"catalog.json").read_text(encoding="utf-8"))
    candidates = {c["path"]: c for s in catalog["slots"] for c in s["candidates"]}
    cfg = ja.read_animations(base.text(ja.HUMANOID + "animation.cfg"))
    h = base.humanoid()
    saber = ja_emitter.Single(base, h)
    model = ghoul2.ModelFile(base.read("models/players/kyle/model.glm"))
    still = np.repeat(np.eye(3, 4)[None], len(h.names), 0)
    hilts = {hand: ghoul2.bolt_matrix(next(s.lods[0] for s in model.surfaces if s.name == f"*{hand}_hand"), still)
             for hand in ("l", "r")}
    for s in slots:
        if not s["cut"]:
            continue
        key = s["name"]
        style = int(key[6])
        stance = style if style >= 6 else 1
        direction = key[-5:]
        seq = [f"BOTH_S{style}_S{stance}_{direction[:2]}",key,f"BOTH_R{style}_{direction[3:]}_S{stance}"]
        s["flow"] = []
        for j, k in enumerate(seq):
            spec = cfg[k]
            ms = ja_review.timing(spec,k,style)
            name = s["key"] if j == 1 else s["key"]+"s"+str(j)
            if j != 1:
                pose = h.file.final(frames(spec))
                resource(data, name, ja_review.motion(k,h,hilts,pose,ms,left=style==6,saber=saber))
            elif ms != s["ms"]:
                raise ValueError("JA timer mismatch " + k)
            s["flow"].append(dict(key=name,name=k,ms=ms,frames=spec[1]))
    roster = {}
    previous = out/"mapped.json"
    mapped = json.loads(previous.read_text(encoding="utf-8")) if not fresh and previous.is_file() else {}
    for i, (path, c) in enumerate(candidates.items()):
        clip, body = c["source"], c["body"]
        if poses is not None:
            with np.load(poses/(clip+".npz"), allow_pickle=False) as cache:
                if str(cache["sha"]) != c["sha256"]:
                    raise ValueError("Pose cache mismatch for "+path)
                matrix = cache["full"]
        else:
            if body not in roster:
                roster[body] = ja.Fighter(game,base,body,fit_arms=True)
                roster[body].cape = None
            fighter = roster[body]
            raw = game.read(fighter.paths[clip])
            if sha(raw) != c["sha256"] or fighter.paths[clip] != path:
                raise ValueError("Source mismatch for "+clip)
            ticks = bnm.Animation(raw,path).ticks
            matrix = fighter._converted(clip,False,np.arange(ticks)).final
        count = len(matrix)
        name = "fullja"+str(i)
        resource(data,name,ja_review.motion(clip,h,hilts,matrix,(count-1)*1000/60,saber=saber))
        mapped[path] = dict(key=name,frames=count,sha256=c["sha256"])
    (out/"slots.json").write_text(as_json(slots),encoding="utf-8")
    (out/"mapped.json").write_text(as_json(mapped),encoding="utf-8")

def extend(game, base, out, *, family=None):
    """Offer full overlays for exact, compatible donor paths with a stock JA bone map."""
    sources = json.loads((out/"originals.json").read_text(encoding="utf-8"))
    mapped = json.loads((out/"mapped.json").read_text(encoding="utf-8"))
    h = base.humanoid()
    saber = ja_emitter.Single(base, h)
    sets = {body: name for name, info in ja.MOVES["sets"].items() if not info.get("own_joints")
            for body in (info["bodies"] or info["clips_of"][:1])}
    roster, skipped = {}, {}
    for row in sources:
        name, path = row["clip"], row["path"]
        if path in mapped or family and not re.search(family, name):
            continue
        members = [row["actor"], *row["bound_bodies"].split()]
        for member in members:
            if member not in sets:
                continue
            profile = sets[member]
            if profile not in roster:
                roster[profile] = ja.Fighter(game, base, profile, h, fit_arms=True)
                roster[profile].cape = None
            fighter = roster[profile]
            if fighter.paths.get(name) == path:
                break
        else:
            continue
        if sha(game.read(path)) != row["sha256"]:
            raise ValueError("Unexpected change to " + path)
        try:
            motion = fighter._converted(name, False, np.arange(row["frames"]))
        except (ValueError, KeyError, IndexError, np.linalg.LinAlgError) as err:
            skipped[path] = str(err)
            continue
        if len(motion.final) != row["frames"] or not np.isfinite(motion.final).all():
            raise ValueError("Invalid pose " + path)
        ref = "converted_" + row["key"]
        resource(out/"ForgeData", ref, ja_review.motion(name,h,fighter.hilts,motion.final,
                 row["seconds"]*1000,left="l" in motion.hands,saber=saber))
        mapped[path] = dict(key=ref, frames=row["frames"], sha256=row["sha256"], hands=motion.hands,
                            profile=profile)
        if len(mapped) % 125 == 0:
            print("Converted",len(mapped),flush=True)
    (out/"mapped.json").write_text(as_json(mapped),encoding="utf-8")
    (out/"unmapped.json").write_text(as_json(skipped),encoding="utf-8")
    print("JA overlays",len(mapped),"conversion errors",len(skipped),flush=True)

def page(out):
    web = Path(__file__).parent / "web"
    template = (web / "forge.html").read_text(encoding="utf-8")
    view = (web / "view.js").read_text(encoding="utf-8").replace("export ", "")
    logic = (web / "forge.js").read_text(encoding="utf-8")
    rows = json.loads((out / "originals.json").read_text(encoding="utf-8"))
    slots = json.loads((out / "slots.json").read_text(encoding="utf-8"))
    slots.sort(key=lambda s: (not s["cut"], s["name"]))
    for s in slots:
        s.update(forge_roles.classify(s["name"]))
        s["fingerprint"] = sha((out / "ForgeData" / (s["key"] + ".js")).read_bytes())
    profiles = ["rots_humanoid_" + ("obiwan" if s == "obi" else s) for s in ja.MOVES["sets"]]
    mapped = json.loads((out/"mapped.json").read_text(encoding="utf-8"))
    for row in rows:
        record = mapped.get(row["path"])
        if record:
            if record["frames"] != row["frames"] or record["sha256"] != row["sha256"]:
                raise ValueError("Unexpected JA conversion length")
            row["mapped"] = record["key"]
            row["hands"] = record.get("hands","r")
    db = dict(sources=rows, slots=slots, sets=profiles, groups=forge_roles.GROUPS)
    db["digest"] = sha(as_json(db).encode())
    # Existing picks use the original catalogue ID. Replays carry individual digests.
    if (out/"combos.json").is_file():
        db["combos"] = json.loads((out/"combos.json").read_text(encoding="utf-8"))
    # Resolve replacement previews after computing the stable selection ID.
    if (out/"fidelity.json").is_file():
        bindings = json.loads((out/"fidelity.json").read_text(encoding="utf-8"))

        def resolve(key, model, digest):
            take = bindings[key]
            if take["model"] != model or take["sha256"] != digest:
                raise ValueError("Rebuild fidelity for " + key)
            return take

        for row in rows:
            if "mapped" in row:
                take = resolve(row["key"], row["model"], row["sha256"])
                row.update(mapped=take["key"], hands=take["hands"])
                if take.get("nativeBlade"):
                    row["nativeBlade"] = take["nativeBlade"]
                if take.get("cloakOnly"):
                    row["cloakOnly"] = True
                name = row["clip"].lower()
                if "_meshanim_" in name or name.endswith("_ck"):
                    row["warning"] = "Auxiliary track. Check the native body before picking."
                elif row["model"] == "native_grievous":
                    row["warning"] = "JA can represent only the primary pair of arms."
        for combo in db.get("combos", []):
            if all(p["path"] in mapped for p in combo["parts"]):
                for part in combo["parts"]:
                    take = resolve(part["native"], combo["model"], part["sha256"])
                    part["preview"] = take["key"]
                    if take.get("nativeBlade"):
                        combo["nativeBlade"] = take["nativeBlade"]
    data = json.dumps(db, ensure_ascii=True, separators=(",", ":"), allow_nan=False).replace("<", "\\u003c")
    html = template.replace("/*DB*/", "const db="+data+";").replace("/*VIEW*/",view).replace("/*FORGE*/",logic)
    (out/"JA_AnimForge.html").write_text(html, encoding="utf-8")
    print("JA_AnimForge", len(rows), len(slots), len(profiles))


if __name__ == "__main__":
    main()
