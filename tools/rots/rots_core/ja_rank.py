"""Rank single sub-strokes. All scores are review aids, never approval.
Coordinates of the probe are forward, left, up relative to the character.
"""
import argparse
from collections import Counter
import csv
import json
from pathlib import Path
import math
import re
import numpy as np
from . import ja, ja_blend, ja_match
from .audit_md import STYLE, frames
from .inventory import write_csv
from .game import Game

ORDER=[2,5,1,3,4,6,7]
DIRECTIONS=["T__B_","TR_BL","_R__L","BR_TL","BL_TR","_L__R","TL_BR"]
WORD={"T__B_":"Overhead","TR_BL":"High right to low left","_R__L":"Right to left",
      "BR_TL":"Low right to high left","BL_TR":"Low left to high right",
      "_L__R":"Left to right","TL_BR":"High left to low right"}


def lerp(values, at):
    at=np.clip(np.asarray(at),0,len(values)-1)
    left=at.astype(int)
    return values[left]+(values[np.minimum(left+1,len(values)-1)]-values[left])*(at-left)[(...,)+(None,)*(values.ndim-1)]


def norm(v):
    return np.linalg.norm(v,axis=-1)


def angle(a,b):
    return np.abs((a-b+180)%360-180)


def duration(spec):
    """Normal saber, base timing before per-style or saber speed modifiers."""
    return max(1,(spec[1]-1)*math.ceil(1000/abs(spec[3]))-1)


def phase(tip):
    distance=norm(np.diff(tip,axis=-2))
    t=np.linspace(0,1,tip.shape[-2])
    arc=np.cumsum(distance,axis=-1)
    arc=np.concatenate([np.zeros_like(arc[...,:1]),arc],axis=-1)
    # Strictly increasing even across a hold. Match the shape of the stock
    # strike while preserving some source acceleration.
    return .5*t+.5*arc/np.maximum(arc[...,-1:],1.e-6)


def sample_times(source,goal,count):
    """Piecewise monotone time map, never sampled outside one measured sweep."""
    t=np.linspace(0,1,count)
    where=np.interp(t,np.linspace(0,1,len(goal)),phase(goal))
    return np.interp(where,phase(source),np.arange(len(source)))


def stock_info(fighter, skel, spec):
    final=skel.final(frames(spec))
    n=fighter.humanoid.number
    path=ja_match.path(fighter,final)
    return dict(path=path,wrist=final[:,n["rhand"]]@np.append(fighter.rest.joints[n["rhand"]],1),
                torso=final[:,n["thoracic"],:,:3],tip=ja_match.tip(path))


def rank_windows(motion, specs, data, size=6400):
    """Score at every source tick. No time reversal, handedness swap or mirroring."""
    labels=list(motion)
    if not labels:
        return []
    goal=data["tip"]
    way,span=ja_match.direction(goal[None])
    seconds=duration(specs)/1000
    ticks=60*seconds
    target_time=np.linspace(0,len(goal)-1,15)
    target=lerp(goal,target_time)
    grip=lerp(data["path"][:,:3],target_time)
    wrist=lerp(data["wrist"],target_time)
    ankles=lerp(data["path"][:,24:30],target_time).reshape(15,2,3)
    heights=lerp(data["path"][:,14],target_time)
    chest=lerp(data["torso"][:,:,1],target_time)
    # Join only for gathering. Window lengths are bounded separately in each
    # clip so a slice cannot leak into a neighbouring motion.
    values={k:np.concatenate([motion[n][k] for n in labels]) for k in next(iter(motion.values()))}
    tip=ja_match.tip(values["path"])
    length=np.array([len(motion[n]["path"]) for n in labels])
    base=np.cumsum(length)-length
    best={}
    steps=np.arange(max(5,math.ceil(ticks*.60)),math.ceil(ticks*1.52)+1)
    for count in steps:
        feasible=np.maximum(0,length-count)
        owner=np.repeat(np.arange(len(labels)),feasible)
        index=np.arange(len(owner))-(np.cumsum(feasible)-feasible)[owner]+base[owner]
        for lo in range(0,len(index),size):
            start=index[lo:lo+size]
            which=owner[lo:lo+size]
            at=start[:,None]+np.linspace(0,count,15)[None]
            probe=lerp(tip,at)
            bearing,width=ja_match.direction(probe)
            off=angle(bearing,way[0])
            rms=np.sqrt(np.mean(norm(probe-target)**2,axis=1))
            # Cull clear misses before examining the wrist, feet and torso.
            useful=(width>max(12,span[0]*.32)) & (off<=46) & (rms<55)
            if not np.any(useful):
                continue
            start,at,which,probe,bearing,width,off,rms=(v[useful] for v in (start,at,which,probe,bearing,width,off,rms))
            path=lerp(values["path"],at)
            hand=norm(path[...,:3]-grip).mean(axis=1)
            handjoint=norm(lerp(values["wrist"],at)-wrist).mean(axis=1)
            feet=norm(path[...,24:30].reshape(-1,15,2,3)-ankles).mean(axis=(1,2))
            hip=np.abs(path[...,14]-heights).max(axis=1)
            facing=norm(lerp(values["torso"][:,:,1],at)-chest).mean(axis=1)
            air=lerp(values["air"],at).max(axis=1)
            root=lerp(values["ground"],at)
            drift=norm(root[:,:,:2]-root[:,:1,:2]).max(axis=1)
            yaw=np.ptp(root[:,:,3],axis=1)
            contact=lerp(values["support"],at).mean(axis=1)
            # Direction reversal in front of the player indicates a second
            # cut. The stock path sets the direction, not the name of a clip.
            axis=np.array([math.cos(math.radians(way[0])),math.sin(math.radians(way[0]))])
            step=np.diff(probe[...,1:]@axis,axis=1)
            front=probe[:,1:,0]>.35*probe[...,0].max(axis=1,keepdims=True)
            reversed_way=np.maximum(-step*front,0).sum(axis=1)
            ratio=count/ticks
            endpoint=norm(probe[:,[0,-1]]-target[[0,-1]])
            bad=(air>2.5) | (hip>12) | (yaw>55) | (reversed_way>16) | (off>23)
            cost=(rms+.38*hand+.22*handjoint+.16*feet+.38*off+.23*endpoint.mean(axis=1)
                  +.45*hip+4*facing+.09*drift+.08*yaw+.55*reversed_way+13*abs(math.log(ratio))
                  +np.minimum(air,15)*1.5+bad*32)
            for x in np.unique(which):
                ids=np.flatnonzero(which==x)
                j=ids[np.argmin(cost[ids])]
                name=labels[x]
                if name in best and best[name]["cost"]<=cost[j]:
                    continue
                a=int(start[j]-base[x])
                best[name]=dict(source=name,first=a,last=a+int(count),cost=float(cost[j]),source_ms=count*1000/60,
                    target_ms=round(seconds*1000),rate=ratio,bearing=bearing[j],direction_error=off[j],width=width[j],
                    ja_bearing=way[0],ja_width=span[0],tip_rms=rms[j],entry=endpoint[j,0],exit=endpoint[j,1],
                    hilt=hand[j],wrist=handjoint[j],feet=feet[j],hip=hip[j],facing=facing[j],air=air[j],
                    source_root=drift[j],root_yaw=yaw[j],two_hands=contact[j],reversal=reversed_way[j],recheck=bool(bad[j]))
    return list(best.values())


def run(game,base,folder,output,styles):
    output.mkdir(exist_ok=True,parents=True)
    fighter=ja.Fighter(game,base,"anakin",fit_arms=True)
    skel=fighter.humanoid.file
    table=ja.read_animations(base.text(ja.HUMANOID+"animation.cfg"))
    with (folder/"arm-audit.csv").open(newline="",encoding="utf-8-sig") as file:
        rows={r["clip"]:r for r in csv.DictReader(file)}
    motion={}
    for name,row in rows.items():
        if row["status"]!="measured" or row["source_weapon"]!="r":
            continue
        if row["attack_events"]=="0" and "attack cue" not in row["tags"]:
            continue
        if re.search(r"impale|kill|grap|captur|_part\d|_jedigr|deca[p]|death|_throw|humangr",name):
            continue
        with np.load(folder/(name+".npz")) as saved:
            motion[name]={k:saved[k] for k in ("path","wrist","torso","air","ground","support")}
    print("Searched clips",len(motion),Counter(rows[n]["body"] for n in motion),flush=True)
    for style in styles:
        source={n:v for n,v in motion.items() if (rows[n]["body"]=="yoda_people")==(style==5)}
        output_rows=[]
        for direction in DIRECTIONS:
            anim="BOTH_A%d_%s"%(style,direction)
            template=stock_info(fighter,skel,table[anim])
            found=rank_windows(source,table[anim],template)
            for record in found:
                r=rows[record["source"]]
                preferred={1:{"dooku"},2:{"anakin","obi"},3:{"vader","mace"},4:{"brute","vader","mace"},5:{"yoda_people"}}[style]
                record.update(slot=anim,body=r["body"],path=r["path"],sha256=r["sha256"],
                              sequence=r["sequences"],source_length_ms=float(r["ms"]))
                record["rank"]=record["cost"]+(0 if r["body"] in preferred else 4)
                if style==2:
                    record["rank"]+=6*(1-record["two_hands"])
                for key,val in record.items():
                    if isinstance(val,(float,np.floating)):
                        record[key]=round(float(val),4)
            found.sort(key=lambda x:x["rank"])
            output_rows+=found
            print(anim,len(found),[(r["source"],r["first"],r["last"],round(r["tip_rms"]),round(r["direction_error"]),round(r["air"],1)) for r in found[:2]],flush=True)
        write_csv(output/(STYLE[str(style)]+".csv"),output_rows)


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    for key in ("extracted","base","audit","output"):
        p.add_argument(key,type=Path)
    p.add_argument("--styles",default="25134")
    p.add_argument("--cache",type=Path)
    a=p.parse_args()
    source=Game(str(a.extracted),str(a.cache) if a.cache else None)
    root=ja.JaBase(str(a.base))
    try:
        run(source,root,a.audit,a.output,map(int,a.styles))
    finally:
        root.close()
        source.close()
