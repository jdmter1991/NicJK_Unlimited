"""Evaluate motion and JA grip/limb invariants on the eligible source library."""
import argparse
import csv
from collections import Counter
import json
from pathlib import Path
import numpy as np
from . import ghoul2, ja, ja_match, ja_arms
from .game import Game
from .inventory import digest, write_csv

# These are source resource directories, not guesses based on attack names.
# Each character must also pass the actual binding lookup on the chosen body.
HUMANS = {"anakin":"anakin","obi":"obi","dooku":"dooku","vader":"vader",
          "obiold":"obiold","cin":"cin","mace":"mace","serra":"serra_people",
          "yoda":"yoda_people","palpatine":"chancellor","jdbrute":"brute",
          "jdknight_a":"knight","padwfem":"padawan"}


def norm(v):
    return np.linalg.norm(v,axis=-1)


def inspect_pose(fighter, final, support):
    n=fighter.humanoid.number
    joints=fighter.rest.joints
    points=lambda name: ja_arms.point(final[:,n[name]],joints[n[name]])
    tag=lambda side: ghoul2.multiply(final[:,n[side+"hang_tag_bone"]],fighter.hilts[side][None])
    palm=lambda side: ja_arms.point(final[:,n[side+"hand"]],fighter.hilts[side][:,3])
    fails=[]
    for side in "rl":
        prev="thoracic"
        arm=[]
        for part in ("clavical","humerus","radius","hand"):
            k=side+part
            delta=norm(points(k)-ja_arms.point(final[:,n[prev]],joints[n[k]]))
            arm.append(delta)
            prev=k
        sh,el,wr=[points(side+s) for s in ("humerus","radius","hand")]
        length=sum(np.linalg.norm(joints[n[side+a]]-joints[n[side+b]]) for a,b in (("humerus","radius"),("radius","hand")))
        extension=norm(sh-wr)/length
        fails.append(np.column_stack([*arm,extension]))
    errors=np.maximum(*fails)
    hilt=tag("r")
    axis=hilt[...,2]
    first=palm("r")
    other=palm("l")
    primary, spacing=fighter.mover.grip_fit
    delta=first-hilt[...,3]
    side_error=norm(delta-axis*(delta*axis).sum(1,keepdims=True))
    other_error=norm(other-first+axis*spacing)
    full=support>.99
    rot=final[...,:3]
    return dict(anchor_err=errors[:,0],shoulder_err=errors[:,1],upper_err=errors[:,2],lower_err=errors[:,3],
                reach=errors[:,4],primary_error=side_error,secondary_error=other_error,
                right_origin_err=norm(delta+primary*axis),
                rotation_error=np.max(np.abs(np.linalg.det(rot)-1),axis=1),
                supported=full,axis=axis,shoulder=points("rhumerus"),elbow=points("rradius"),
                wrist=points("rhand"),torso=final[:,n["thoracic"],:,:3],
                head=points("cranium"),left_wrist=points("lhand"),hip=points("pelvis"))


def audit(fighter, name, ticks):
    """Compare two exports of precisely the same motion, through GLA packing."""
    binds=fighter.mover.grip_fit
    fighter.mover.grip_fit=None
    try:
        old=fighter._converted(name,False,np.arange(ticks))
    finally:
        fighter.mover.grip_fit=binds
    new=fighter._converted(name,False,np.arange(ticks))
    support=fighter.mover.support
    row={}
    for prefix,data in [("legacy",old),("fit",new)]:
        if not np.isfinite(data.final).all():
            raise ValueError("Invalid pose after packing")
        q=inspect_pose(fighter,data.final,support)
        for k in ("anchor_err","shoulder_err","upper_err","lower_err","reach","primary_error","right_origin_err","rotation_error"):
            row[prefix+"_"+k]=round(float(q[k].max()),5)
        row[prefix+"_at_full_reach"]=int(np.count_nonzero(q["reach"]>=.999))
        close=q["secondary_error"][q["supported"]]
        row[prefix+"_support_mean"]=round(float(np.mean(close)),4) if close.size else ""
        row[prefix+"_support_worst"]=round(float(close.max()),4) if close.size else ""
        if prefix=="legacy":
            prev=q
    row["two_hand_ticks"]=int(q["supported"].sum())
    row["blade_axis_change_deg"]=round(float(np.degrees(np.arccos(np.clip((ja_arms.safe_unit(q["axis"])*ja_arms.safe_unit(prev["axis"])).sum(1),-1,1))).max()),4)
    row["source_weapon"]=new.hands
    row["root_class"]=new.kind
    row["max_air"]=round(float(new.air.max()),3)
    path=ja_match.path(fighter,new.final)
    more={key:q[key] for key in ("primary_error","secondary_error","reach","wrist","left_wrist","elbow","hip","torso","shoulder","head")}
    return row,dict(path=path,ground=new.ground,air=new.air,support=support,**more)


def collect(game,base,inventory,output):
    output.mkdir(exist_ok=True,parents=True)
    by_body={}
    with inventory.open(encoding="utf-8-sig",newline="") as src:
        for record in csv.DictReader(src):
            body=HUMANS.get(record["folder"])
            if not body or "R" not in record["weapon_tracks"] or record["unique_stem"]!="True":
                continue
            if record["paired_channel"]=="True" or record["attack_events"]=="0" and "attack cue" not in record["tags"] and body!="yoda_people":
                continue
            by_body.setdefault(body,[]).append(record)
    result=[]
    for body,records in sorted(by_body.items()):
        fighter=ja.Fighter(game,base,body,fit_arms=True)
        fighter.cape=None  # The test model is JA Kyle, including for conversions from a robed fighter.
        for r in records:
            name=r["clip"]
            row={k:r[k] for k in ("clip","path","sha256","ticks","ms","gameplay_classes","sequences","attack_events","tags")}
            row["body"]=body
            row["status"]="not available on this rig"
            result.append(row)
            if name not in fighter.paths or fighter.paths[name].lower()!=r["path"].lower():
                continue
            if digest(game.read(fighter.paths[name]))!=r["sha256"]:
                raise ValueError("Source changed since inventory")
            try:
                analysis,data=audit(fighter,name,int(r["ticks"]))
                row.update(analysis,status="measured")
                # This cache is local to the test, not a way to export or apply a mapping.
                np.savez(output/(name+".npz"),**{k:v.astype(np.float32) for k,v in data.items()})
            except (ValueError, FloatingPointError, KeyError, ja.FormatError) as err:
                row.update(status="excluded",reason=str(err))
        print(body,len(records),Counter(x["status"] for x in result if x["body"]==body),flush=True)
        write_csv(output/"arm-audit.csv",result)
    return result


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    for key in ("extracted","base","inventory","output"):
        p.add_argument(key,type=Path)
    p.add_argument("--cache",type=Path)
    a=p.parse_args()
    source=Game(str(a.extracted),str(a.cache) if a.cache else None)
    root=ja.JaBase(str(a.base))
    try:
        with np.errstate(divide="raise",invalid="raise"):
            collect(source,root,a.inventory,a.output)
    finally:
        root.close()
        source.close()
