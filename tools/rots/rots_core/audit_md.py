"""Compare MD or other JA skeleton sets with unmodified JA by bone data, including reversed clips.

Run from tools/rots with --help. Input packs are read-only. CSV rows cover shared,
missing and extra names. Never interpret a frame index change as a replacement.
"""
import argparse
from collections import Counter, defaultdict
import csv
import hashlib
import json
import math
from pathlib import Path
import re
import zipfile

import numpy as np

from . import ghoul2, ja

STYLE = dict(zip("1234567", ("Fast", "Medium", "Strong", "Desann", "Tavion", "Dual", "Staff")))
LIMBS = "pelvis lower_lumbar thoracic cranium rclavical rhumerus rradius rhand rhang_tag_bone lclavical lhumerus lradius lhand lhang_tag_bone lfemurYZ ltibia ltalus rfemurYZ rtibia rtalus".split()


# These historical animation names do not indicate the invoking style.
# Keep the underlying names in both columns for exact move-table lookup.
SPECIAL_STYLE = {
    "BOTH_A2_STABBACK1": "Fast / staff",
    "BOTH_A1_SPECIAL_YODA": "Tavion",
    "BOTH_SPINATTACK6": "Dual",
    "BOTH_SPINATTACK7": "Staff",
    "BOTH_STABDOWN_DUAL": "Dual",
    "BOTH_STABDOWN_STAFF": "Staff",
}


def describe(name):
    if name in SPECIAL_STYLE:
        return SPECIAL_STYLE[name], "Special"
    if re.fullmatch(r"BOTH_A[1-7]_(?:TL_BR|TR_BL|_L__R|_R__L|BL_TR|BR_TL|T__B_)", name):
        return STYLE[name[6]], "Directional attack"
    if re.match(r"BOTH_A[1-7]_",name):
        return STYLE[name[6]], "Special"
    # These four are draw and holster switches, outside the stroke groups.
    if name in ("BOTH_S1_S6", "BOTH_S6_S1", "BOTH_S1_S7", "BOTH_S7_S1"):
        return ("Dual" if "6" in name else "Staff"), "Stance change"
    defense = re.match(r"BOTH_([PKHV])([167])_", name)
    if defense:
        style = "Single" if defense[2] == "1" else STYLE[defense[2]]
        return style, {"P": "Parry", "K": "Knockaway", "H": "Broken parry", "V": "Reflected attack"}[defense[1]]
    m = re.match(r"BOTH_([STRBD])([1-7])_", name)
    if m:
        return STYLE[m[2]], {"S": "Start", "T": "Transition", "R": "Return",
                             "B": "Bounce", "D": "Deflection"}[m[1]]
    for pattern, style in [(r"FORCELEAP2", "Strong"), (r"JUMPFLIP", "Medium"),
                           (r"JUMPATTACK6", "Dual"), (r"JUMPATTACK7|BUTTERFLY", "Staff"),
                           ("LUNGE2", "Fast"), ("SPINATTACK|STABDOWN|ROLL_STAB|ATTACK_BACK|_SPECIAL", "Shared")]:
        if re.search(pattern, name):
            return style, "Special"
    if re.match(r"(BOTH|LEGS)_(RUN|WALK|STRAFE|LAND|JUMP|TURN|ROLL|FORCEJUMP|FORCELAND|INAIR|HOP|SWIM|CROUCH|WALL_RUN|FLIP)", name):
        return "Shared", "Locomotion"
    if re.match(r"BOTH_(STAND|SABER|SITH|JEDI)", name):
        return "Shared", "Stance / saber"
    if re.match(r"(BOTH|TORSO)_(FORCE(GRIP|LIGHTNING|PUSH|PULL|HEAL|DRAIN|_)|MINDTRICK)", name):
        return "Shared", "Force"
    return "Shared", "Other"


def frames(spec):
    lo, n, loop, fps = spec
    idx = np.arange(lo, lo+n)
    return idx if fps >= 0 else idx[::-1]


def summary(spec):
    if spec is None:
        return [""] * 6
    first, count, loop, rate = spec
    return [first, first+count-1, loop, rate, round(1000*count/abs(rate), 3) if rate else "",
            count*math.ceil(1000/abs(rate)) if rate else ""]


def valid(spec, skel):
    return spec and 0 <= spec[0] and spec[1] > 0 and spec[0]+spec[1] <= len(skel.packed) and spec[3] != 0


def locs(skel, hilt):
    # Decode the actual parent chain, using the poses at the bone origins.
    bones = [skel.names.index(n) for n in LIMBS]
    out = np.empty((len(skel.packed), len(bones)+1, 3), dtype=np.float32)
    for start in range(0, len(out), 1536):
        end = min(len(out), start+1536)
        final = skel.final(slice(start, end))
        world = ghoul2.multiply(final[:,bones], skel.base[None,bones])
        out[start:end,:-1] = world[...,3]
        weapon = ghoul2.multiply(final[:,skel.names.index("rhang_tag_bone")],hilt[None])
        out[start:end,-1] = weapon[...,3] + 40*weapon[...,2]
    if not np.isfinite(out).all():
        raise ValueError("Invalid joint in " + skel.name)
    return out


def poses(p, spec):
    clip = p[frames(spec)]
    at = np.linspace(0, len(clip)-1, 21)
    low = at.astype(int)
    return clip[low]+(clip[np.minimum(low+1, len(clip)-1)]-clip[low])*(at-low)[:, None, None]


def cmp(a, b, sa, sb, pa, pb):
    if not a:
        return "Additional", [""]*6, "No vanilla identifier"
    if not b:
        return "Absent", [""]*6, "No matching identifier"
    if not valid(a, sa) or not valid(b, sb):
        return "Empty / invalid", [""]*6, "Check frame span or disabled entry"
    if pb is None:
        return "Distinct skeleton", [""]*6, "No human skeleton correspondence"
    av, bv = sa.packed[frames(a)], sb.packed[frames(b)]
    delta = np.linalg.norm(poses(pa,a)-poses(pb,b), axis=-1)
    tip = delta[:, -1]
    delta = delta[:, :-1]
    metrics = [round(float(x), 4) for x in [delta[0].mean(), delta[-1].mean(), delta.mean(),
                                          delta.max(), delta[:, LIMBS.index("rhang_tag_bone")].mean(), tip.mean()]]
    if np.array_equal(av, bv) and np.array_equal(sa.base,sb.base):
        status = "Same poses" if a[2:]==b[2:] else "Timing / loop only"
    elif metrics[2] <= 0.12 and metrics[3] <= 0.8 and metrics[5] <= 0.6:
        status = "Near stock" if a[2:]==b[2:] else "Near stock, timing change"
    elif metrics[2] < 0.35 and metrics[5] < 1:
        status = "Minor differences"
    else:
        status = "Different poses"
    flags = []
    if a[0]!=b[0]:
        flags.append("relocated")
    if a[1]!=b[1]:
        flags.append("frame count")
    if a[2]!=b[2]:
        flags.append("loop")
    if a[3]!=b[3]:
        flags.append("rate or direction")
    if metrics[0]>3 or metrics[1]>3:
        flags.append("review seam")
    if not flags:
        flags.append("same metadata" if a == b else "review")
    return status, metrics, ", ".join(flags)


def mappings(cfg):
    groups=defaultdict(list)
    for line in Path(cfg).read_text(encoding="latin1").splitlines():
        bits=line.split("//")[0].split()
        if len(bits)>=3 and bits[0].lower()=="skeleton":
            groups[bits[2].replace("\\","/").lower().split("/")[-2]].append(bits[1].lower())
    return groups


def event_table(data):
    events=defaultdict(list)
    for line in data.decode("latin1").splitlines():
        v=line.split("//")[0].split()
        if v and v[0].upper().startswith(("BOTH_", "LEGS_", "TORSO_")):
            events[v[0].upper()].append(" ".join(v[1:]))
    return events


def compare(base, pack, cfg, dest):
    dest.mkdir(parents=True,exist_ok=True)
    target=ja.JaBase(str(base))
    stock=target.humanoid().file
    original=ja.read_animations(target.text(ja.HUMANOID+"animation.cfg"))
    events=event_table(target.read(ja.HUMANOID+"animevents.cfg"))
    kyle = ghoul2.ModelFile(target.read("models/players/kyle/model.glm"))
    point = next(s.lods[0] for s in kyle.surfaces if s.name == "*r_hand")
    hilt = ghoul2.bolt_matrix(point, np.repeat(np.eye(3,4)[None],len(stock.names),0))
    pa=locs(stock, hilt)
    models=mappings(cfg)
    result=[]
    timing=["start", "end_inclusive", "loop", "fps", "duration_ms", "frame_span_ms"]
    with zipfile.ZipFile(pack) as z, (dest/"comparison.csv").open("w",newline="",encoding="utf-8-sig") as file:
        w=csv.writer(file)
        w.writerow(["set","configured_models","style","family","vanilla_id","set_id","status",
                    *["ja_"+s for s in timing],*["set_"+s for s in timing],
                    "start_mean_units","end_mean_units","motion_mean_units","worst_units",
                    "right_tag_mean_units","tip_mean_units","event_lines","observations"])
        names={k.lower():k for k in z.namelist()}
        for name in sorted(k for k in names if k.startswith("models/players/") and k.endswith(".gla")):
            prefix=name.rsplit("/",1)[0]+"/"
            variant=prefix.split("/")[-2]
            gladata=z.read(names[name])
            sk=ghoul2.SkeletonFile.read(gladata)
            setcfg=ja.read_animations(z.read(names[prefix+"animation.cfg"]).decode("latin1"))
            evt=event_table(z.read(names[prefix+"animevents.cfg"])) if prefix+"animevents.cfg" in names else {}
            compatible=sk.names==stock.names and sk.parents==stock.parents
            pb=locs(sk, hilt) if compatible else None
            stats=defaultdict(Counter)
            for key in sorted(set(original)|set(setcfg)):
                a,b=original.get(key),setcfg.get(key)
                status,metrics,notes=cmp(a,b,stock,sk,pa,pb)
                style,family=describe(key)
                stats["total"][status]+=1
                stats[family][status]+=1
                stats[style+" / "+family][status]+=1
                w.writerow([variant," ".join(models[variant]),style,family,key if a else "",key if b else "",status,
                            *summary(a),*summary(b),*metrics,"same" if events.get(key)==evt.get(key) else "changed",notes])
            result.append(dict(set=variant,file=names[name],models=models[variant],frames=len(sk.packed),bones=len(sk.names),
                               sha256=hashlib.sha256(gladata).hexdigest(),compatible=compatible,counts=stats))
            print(variant,len(models[variant]),dict(stats["total"]),flush=True)
    (dest/"sets.json").write_text(json.dumps(result,indent=2),encoding="utf8")
    target.close()
    return result


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    for key in ("base","pack","config","out"):
        p.add_argument(key,type=Path)
    opt=p.parse_args()
    compare(opt.base,opt.pack,opt.config,opt.out)
