"""Index the user's extracted animation library and join it to the gameplay program.
Paths and digests, not abbreviated names, identify files. No asset bytes are included.
Run from tools/rots with 'python -m rots_core.inventory --help'.
"""
from collections import Counter, defaultdict
from pathlib import Path
import argparse
import csv
import hashlib
import json
import re

import numpy as np
from . import ban, bnm, coords, ja, ja_root, native
from .game import Game

ATTACKS = {"WeaponAttack", "SpawnAttack", "AttackWindowHand", "DamageTarget", "SetAttackType"}
TAGS = (
    ("paired / clash", r"grappl|clash|(?<!b)lock|struggle|blade.?bind|duel.?break"),
    ("counter", r"counter|riposte|revers|atkdf|retaliat"),
    ("parry / deflect", r"parr|deflec|blastdef|boltdef"),
    ("guard", r"guard|block|defend"),
    ("dodge", r"dodge|evad|roll|sidestep"),
    ("reaction", r"hitre|hit_re|hitair|airhit|knock|stagger|stun|flinch|_kd_|onback|onfront"),
    ("defeat", r"death|die_|_dead"),
    ("recovery", r"recover|getup|_out\b|end_attack|_return"),
    ("turn", r"turn|pivot|rotate"),
    ("landing", r"land|jump_out"),
    ("jump", r"jump|aerial|airborne|leap|flip"),
    ("idle", r"idle|stance|ready"),
    ("run", r"run|sprint"),
    ("walk", r"walk"),
    ("strafe / stalk", r"strafe|stalk"),
    ("locomotion", r"_nav_|movement|locomotion"),
    ("Force", r"force|_frc_|lightning|push|throw|pull|choke|levitate"),
    ("special", r"special|focus|finisher|execute|decap|impale|spin|launch"),
    ("combo", r"combo|chain|follow|sequence"),
    ("attack cue", r"attack|_atk|_att_|slash|slice|cut_|swing|stab|thrust|strike|kick|punch"),
    ("cloth", r"cloak|cape|cloth"),
    ("facial", r"facialanim|meshanim_(?:eyeballs|eyebrows|eyes|mouth)"),
    ("intro / outro", r"_(?:intro|outro)\b"),
    ("interaction", r"useconsole|_signal_"),
    ("wall impact", r"wallsplat|_ws_(?:lnd|slidedown|hit)"),
    ("shut down", r"_shutdown"),
    ("grab cue", r"_grab|_submission"),
    ("dash / charge cue", r"_dash_|_charge_|_repel_|_pace\b"),
    ("mode change", r"_trans(?:in|out)_"),
    ("windup cue", r"_rearback"),
    ("ranged cue", r"_fire\b|_shoot\b"),
    ("test", r"(?:^|[\\ /\t])test(?:\.bnm)?(?: |$)"),
)


def digest(data):
    return hashlib.sha256(data).hexdigest()


def stem(key):
    return key.replace("\\", "/").rsplit("/", 1)[-1].lower().removesuffix(".bnm")


def categories(labels, functions):
    labels = labels.lower()
    tags = [name for name, pattern in TAGS if re.search(pattern, labels)]
    if ATTACKS & functions:
        tags.insert(0, "attack event")
    if "PartnerPlay" in functions and "paired / clash" not in tags:
        tags.insert(0, "paired / clash")
    return tags or ["unclassified"]


# Names below are the flags in codemp/game/bg_rots.h. The ATTACK state alone is
# shared by rolls, dodges and some jumps. Require an actual damage window for chains.
STATE = {2: "reaction", 3: "guard", 4: "falling", 5: "stalk", 8: "airborne",
         13: "idle", 14: "paired", 15: "knockdown", 16: "grab", 17: "grab reaction",
         22: "counter", 34: "locked", 51: "Force attack", 52: "light attack", 53: "strong attack"}
CONTACT = ATTACKS - {"SetAttackType"}


def targets(value):
    """Literal script targets, including both arms of conditionals. Never guess a temporary."""
    if not isinstance(value, list) or not value:
        return
    if value[0] == "seq":
        yield value[1]
    elif value[0] == "?":
        for possibility in value[2:]:
            yield from targets(possibility)


def recording_links(refs, runs):
    """The original game's own sequence chains. A last recorded swing need not be a lethal finisher."""
    lookup = {(row["actor"], row["sequence"]): row for uses in refs.values() for row in uses}
    hits = {key for key, row in lookup.items() if CONTACT.intersection(row["functions"])}
    seen = defaultdict(Counter)
    edges = Counter()
    origin = {}
    if runs:
        for index in sorted(runs.glob("*/index.csv")):
            with index.open(encoding="utf-8-sig", newline="") as file:
                for rec in csv.DictReader(file):
                    if rec.get("lost") != "0" or rec.get("placed") != "yes":
                        continue
                    for side in "12":
                        actor = rec["p" + side]
                        chain = [v.strip() for v in rec["chain" + side].split(">") if v.strip()]
                        for i, name in enumerate(chain):
                            key = actor, name
                            if key not in lookup:
                                continue
                            before = chain[i-1] if i else ""
                            after = chain[i+1] if i+1 < len(chain) else ""
                            prev, nxt = (actor, before) in hits, (actor, after) in hits
                            evidence = index.parent.name + "/" + rec["name"] + ".csv"
                            seen[key]["observed"] += 1
                            if key in hits:
                                if prev:
                                    seen[key]["follow-up"] += 1
                                elif before:
                                    seen[key]["opening"] += 1
                                if prev and after and not nxt:
                                    seen[key]["last in chain"] += 1
                                if nxt:
                                    seen[key]["combo"] += 1
                            if prev and key not in hits and "reaction" not in lookup[key]["state"]:
                                seen[key]["after attack"] += 1
                            if after:
                                edge = actor, name, after
                                edges[edge] += 1
                                origin.setdefault(edge, (evidence, side))
    for key, row in lookup.items():
        row["observations"] = seen[key]["observed"]
        row["roles"] = sorted(k for k in seen[key] if k != "observed")
    return [dict(actor=a, sequence=b, follows=c, observations=count, example=origin[a,b,c][0],
                 player=origin[a,b,c][1], chained_contacts=(a,b) in hits and (a,c) in hits)
            for (a,b,c), count in sorted(edges.items())]


def resolve_clips(refs, alternatives, records):
    bodies = defaultdict(set)
    for name, binding in native.BODIES.items():
        bodies[binding.rules].add(name)
    uses = defaultdict(list)
    for key, slots in refs.items():
        matches = alternatives[key]
        for ref in slots:
            via = [path for path in matches if bodies[ref["actor"]].intersection(records.get(path.lower(), {}))]
            path = matches[0] if len(matches) == 1 else via[0] if len(via) == 1 else ""
            ref.update(path=path, resolution=("unique" if len(matches) == 1 else
                       "body binding" if path else "ambiguous" if matches else "missing"))
            if path:
                uses[path].append(ref)
    return uses


def program_index(program):
    functions = {k: v["name"] for k, v in program["functions"].items()}
    table = defaultdict(list)
    for seq in program["sequences"]:
        table[seq["func"]].append(seq)
    refs = defaultdict(list)
    for actor, meta in program["classes"].items():
        for slot, name, func, clip in meta.get("slots", []):
            if not clip:
                continue
            candidates = [s for s in table[func] if actor in s["classes"]]
            match = next((s for s in candidates if s["slot"] == slot), candidates[0] if candidates else {})
            calls = [e for e in match.get("events", []) if e.get("do") == "call"]
            used = set(functions.get(str(e.get("fn")), "") for e in calls)
            used.discard("")
            events = [{k: e[k] for k in ("on","at","args") if k in e} | {"action": functions[e["fn"]]}
                      for e in calls if functions.get(e.get("fn")) in ATTACKS | {"BladeTrail", "BladeTrail2", "PartnerPlay", "DeflectBolt"}]
            nxt = match.get("next") or {}
            refs[stem(clip)].append(dict(actor=actor, slot=slot, sequence=name, function=func,
                    clip=clip, speed=match.get("speed"), category=match.get("category") or "",
                    goes_to=nxt.get("to") if isinstance(nxt, dict) else None,
                    state=[STATE[key] for key in match.get("flags", []) if key in STATE],
                    offers=sorted(set(name for e in match.get("events", []) if e["do"] in ("branch", "offer")
                                     for name in targets(e.get("to")))),
                    functions=sorted(used), events=events))
    return refs


def write_csv(dest, records):
    keys = list(dict.fromkeys(k for row in records for k in row))
    with dest.open("w", newline="", encoding="utf-8-sig") as file:
        w = csv.DictWriter(file, keys)
        w.writeheader()
        for row in records:
            w.writerow({k: json.dumps(v, ensure_ascii=False, separators=(",",":")) if isinstance(v, (list, dict)) else v for k,v in row.items()})


def directions(points):
    # Measurements are from the character, forward +X, left +Y, up +Z.
    if len(points) < 3:
        return {}
    velocity = np.diff(points, axis=0)
    speed = np.linalg.norm(velocity, axis=1)
    peak = int(np.argmax(speed))
    first, end = peak, peak + 1
    while first > 0 and speed[first-1] > .45*speed[peak]:
        first -= 1
    while end < len(speed) and speed[end] > .45*speed[peak]:
        end += 1
    way = points[end]-points[first]
    angle = np.degrees(np.arctan2(way[2],way[1]))
    octant = int(np.floor(angle/45 + .5)) % 8
    word = ["left","upper left","up","upper right","right","lower right","down","lower left"][octant]
    if np.linalg.norm(way) < 1:
        word = "nearly still"
    elif abs(way[0]) > np.linalg.norm(way[1:]):
        word = "forward" if way[0] > 0 else "back"
    return dict(peak_tick=peak+1, sweep_start=first, sweep_end=end, peak_direction=word,
                peak_units_per_second=float(speed[peak])*60, tip_path=float(speed.sum()),
                sweep_forward=way[0], sweep_left=way[1], sweep_up=way[2],
                blade_reach=points[:,0].max(), tip_min_z=points[:,2].min(),tip_max_z=points[:,2].max())


def measure(pose):
    track = ja_root.way(pose)
    if not np.isfinite(track).all() or not np.isfinite(pose.world).all():
        raise ValueError("nonfinite matrices")
    travel = np.linalg.norm(np.diff(track[:,:2],axis=0),axis=-1).sum()
    points = pose.standing()[:,:,3,:3]*coords.SCALE
    row = dict(sample="decoded pose", unmapped_tracks=len(pose.unknown), ground_path=travel,
               displacement=np.linalg.norm(track[-1,:2]), forward=track[-1,0], left=track[-1,1],
               vertical_range=np.ptp(track[:,2]), turn_degrees=track[-1,3], hip_range=np.ptp(points[:,0,1]),
               low_bone_range=np.ptp(points[:,:,1].min(axis=1)), weapon_tracks="")
    for side,slot in [("R",bnm.RIGHT_HAND),("L",bnm.LEFT_HAND)]:
        w = pose.weapon(slot)
        if w is None:
            continue
        w = w @ np.linalg.inv(pose.origin)
        row["weapon_tracks"] += side
        base = w[:,3,:3] * coords.SCALE
        axis = w[:,1,:3]
        axis = axis/np.maximum(np.linalg.norm(axis,axis=1,keepdims=True),1e-8)
        # Standard length probe for comparisons. This is not a damage hitbox.
        tip = (base + 40*axis)[:,[2,0,1]] * [1,-1,1]
        if side == "R" or "tip_path" not in row:
            row.update(directions(tip))
        if side == "L":
            row["left_tip_path"] = np.linalg.norm(np.diff(tip,axis=0),axis=1).sum()
    return row

def raw_measure(anim):
    ticks=np.arange(anim.ticks)
    tracks = [t.positions(ticks) for t in anim.tracks if t.pos is not None and len(t.pos)>0]
    moving = sum(1 for p in tracks if p is not None and np.ptp(p,axis=0).max()>1e-4)
    turns = sum(1 for t in anim.tracks if t.rot is not None and len(t.rot)>0 and np.ptp(t.rot,axis=0).max()>1e-4)
    return dict(sample="decoded tracks only", translating_tracks=moving, rotating_tracks=turns)


def build(game, program, output, runs=None):
    output.mkdir(parents=True,exist_ok=True)
    records, skeletons = defaultdict(dict), {}
    mesh_folders = {}
    mistakes = []
    keys = ban.animation_keys(game)
    bone_names = bnm.BoneNames(game.text(bnm.BoneNames.PATH))
    refs = program_index(program)
    for path in game.names("*.ban"):
        body = path.split("\\")[-1][:-4]
        try:
            binding = ban.BindingFile(game.read(path), path)
            for clip, record in zip(binding.resolve(keys),binding.records):
                if clip:
                    records[clip.lower()].setdefault(body,record)
            # Several horde .ban files live next to their regular character's mesh.
            folder = path.split("\\")[-2]
            own = path[:-4]+".msh"
            if game.has(own):
                mesh_folders[body]=own
                skeletons[body]=ja.Skeleton(native.msh.MeshFile(game.read(own),own).models[0].bones)
            else:
                mesh_folders[body]="meshes\\chars\\%s\\%s.msh" % (folder,folder)
                skeletons[body]=ja.Skeleton(native.body_mesh(game,folder).bones)
        except (ValueError, KeyError, OSError, ja.FormatError) as err:
            mistakes.append([path,str(err)])
    files = sorted(game.names("*.bnm"))
    byname = Counter(map(stem,files))
    alternatives=defaultdict(list)
    for path in files:
        alternatives[stem(path)].append(path)
    slot_uses = resolve_clips(refs, alternatives, records)
    chains = recording_links(refs, runs)
    if runs:
        write_csv(output/"chains.csv",chains)
    rows = []
    for path in files:
        key=stem(path)
        owners=records.get(path.lower(),{})
        uses=slot_uses[path]
        labels = " ".join([path]+[r["sequence"]+" "+r["category"] for r in uses])
        functions=set(f for u in uses for f in u["functions"])
        tags=categories(labels,functions)
        states=sorted(set(tag for u in uses for tag in u["state"]))
        roles=sorted(set(tag for u in uses for tag in u["roles"]))
        if CONTACT.intersection(functions) and ("guard" in states or "counter" in states):
            roles.append("defensive attack")
        entry=dict(clip=key, folder=path.split("\\")[-2], tags=" | ".join(tags), path=path,
                   bound_bodies=" ".join(sorted(owners)), gameplay_classes=" ".join(sorted({r["actor"] for r in uses})),
                   sequences=" | ".join(sorted({r["sequence"] for r in uses})),
                   gameplay_references=len(uses), attack_events=sum(len([e for e in r["events"] if e["action"] in ATTACKS]) for r in uses),
                   unique_stem=byname[key]==1, measured_body="", states=" | ".join(states),
                   roles=" | ".join(roles), observed_sequences=sum(u["observations"] for u in uses))
        try:
            data=game.read(path)
            anim=bnm.Animation(data,path)
            entry.update(sha256=digest(data), ticks=anim.ticks, ms=round(1000*anim.seconds,3),
                         tracks=len(anim.tracks),root_mode=bnm.ROOT_MODES[anim.root_mode],
                         auxiliary=" ".join(str(s) for s in anim.auxiliary),paired_channel=0 in anim.auxiliary)
            candidates=[b for b in owners if b in skeletons]
            if candidates:
                folder = entry["folder"]
                names = [bone_names[t.bone].lower() for t in anim.tracks[1:]]
                def score(body):
                    return (sum(skeletons[body].index(n)>=0 for n in names),body==folder,body.endswith(folder),
                            body==ja.MADE_FOR.get(folder),body=="anakin",body)
                selected=max(candidates,key=score)
                pose=ja.Pose(skeletons[selected],anim,bone_names,binding=owners[selected])
                entry["measured_body"]=mesh_folders[selected]
                entry["measured_binding"]=selected
                entry.update(measure(pose))
            else:
                entry.update(raw_measure(anim))
        except (ValueError, KeyError, IndexError, OSError, ja.FormatError, np.linalg.LinAlgError) as err:
            mistakes.append([path,str(err)])
            entry.update(sample="unavailable",reason=str(err))
        for name,val in entry.items():
            if isinstance(val,(float,np.floating)):
                entry[name]=round(float(val),4)
        rows.append(entry)
        if len(rows)%200==0:
            print("Measured",len(rows),"of",len(files),flush=True)
    write_csv(output/"clips.csv",rows)
    all_refs=[dict(file_count=byname[clip],matches=alternatives[clip],**ref) for clip,uses in refs.items() for ref in uses]
    write_csv(output/"gameplay.csv",all_refs)
    stats=dict(files=len(files),samples=Counter(r["sample"] for r in rows),
               bound=sum(bool(r["bound_bodies"]) for r in rows),gameplay=sum(r["gameplay_references"]>0 for r in rows),
               weapon_tracks=sum(bool(r.get("weapon_tracks")) for r in rows),
               by_folder=Counter(r["folder"] for r in rows),sequences=len(program["sequences"]),
               slot_refs=len(all_refs),resolved_refs=sum(bool(r["path"]) for r in all_refs),
               resolution=Counter(r["resolution"] for r in all_refs),edges=len(chains),
               roles=Counter(role for r in rows for role in r["roles"].split(" | ") if role),
               tags=Counter(tag for r in rows for tag in r["tags"].split(" | ")),errors=mistakes)
    (output/"coverage.json").write_text(json.dumps(stats,indent=2),encoding="utf-8")
    print(stats["samples"],"errors",len(mistakes),"weapon tracks",stats["weapon_tracks"])
    return stats


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("extracted",type=Path)
    parser.add_argument("program",type=Path)
    parser.add_argument("output",type=Path)
    parser.add_argument("--cache",type=Path)
    parser.add_argument("--runs",type=Path,help="Original run groups, each with its own index.csv")
    args=parser.parse_args()
    source=Game(str(args.extracted),str(args.cache) if args.cache else None)
    try:
        build(source,json.loads(args.program.read_text(encoding="utf-8")),args.output,args.runs)
    finally:
        source.close()
