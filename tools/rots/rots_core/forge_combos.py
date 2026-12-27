"""Build AnimForge timelines from intact, consecutive gameplay recordings."""
import argparse
import csv
import hashlib
import itertools
import json
from pathlib import Path
from .inventory import CONTACT
from .animforge import Library, resource, ja_review, Game

ACTORS = dict(Anakin="anakin", Obiwan="obi", OldObiwan="oldobi", Dooku="dooku",
              Mace="mace", CinDrallig="cin", Vader="vader", Yoda="yoda", Serra="serra",
              Grievous="grievous", JediKnight="jedik", JDBrute="jedib", PadwFem="jedip",
              jdsniper="jedis", GrievBGuard="gbguard")


def rows(path):
    with path.open(encoding="utf-8-sig", newline="") as stream:
        yield from csv.DictReader(stream)


def attacks(actor, chain, hits):
    """Keep contiguous runs within a single recording. Never join separate observations."""
    for valid, group in itertools.groupby(chain, lambda s: (actor, s) in hits):
        if valid:
            yield tuple(group)


def timeline(data, side, names, catalog, actor, bind):
    groups = [(seq, list(run)) for seq, run in itertools.groupby(data, lambda r:r["seq"+side])]
    for i in range(len(groups)):
        end = i+len(names)
        if tuple(seq for seq, _ in groups[i:end]) != names:
            continue
        take = groups[i:end]
        if i and groups[i-1][1][-1]["anim"+side].lower() in catalog:
            take.insert(0, (groups[i-1][0], groups[i-1][1][-2:]))
        if end < len(groups) and groups[end][0] in ("Idle", "Alt_Idle"):
            tail = groups[end][1]
            n = int(tail[0]["blendlen"+side] or 0)
            take.append((groups[end][0], tail[:max(3,n+3)]))
        parts, last, model = [], None, None
        for seq, run in take:
            for clip, frames in itertools.groupby(run,lambda r:r["anim"+side].lower()):
                source = catalog.get(clip)
                if not source:
                    return None
                native = bind(actor, source)
                if not native:
                    if seq not in names:
                        continue
                    return None
                samples = []
                for row in frames:
                    tick = int(row["tick"])
                    if last is not None and tick != last+1:
                        return None
                    last = tick
                    frame = float(row["frame"+side])
                    if not 0 <= frame < source["frames"]+0.001:
                        return None
                    blend = int(row["blendlen"+side] or 0)
                    elapsed = int(row["blend"+side] or 0)
                    samples.append([round(min(frame,source["frames"]-1),4),
                                    min(1,max(0,elapsed/blend)) if blend else 1,
                                    *[float(row[key+side]) for key in ("x","y","z","fx","fz")]])
                parts.append(dict(native=native,path=source["path"],sha256=source["sha256"],sequence=seq,
                                  samples=samples))
        return parts


def collect(gameplay, runs, output, game):
    library = Library(game,list(rows(gameplay.parent/"clips.csv")))
    rebound = {}
    def bind(actor,source):
        if source["actor"] == actor:
            return source["key"]
        if (actor,source["path"].lower()) not in library.records:
            return None
        key = "shared_"+actor+"_"+source["key"]
        if key not in rebound:
            data = library.clip(actor,source["path"])
            resource(output/"ForgeData",key,ja_review.encode(data))
            rebound[key]=True
        return key
    originals = json.loads((output/"originals.json").read_text(encoding="utf-8"))
    by_name = {}
    for c in originals:
        name = c["clip"].lower()
        by_name[name] = None if name in by_name else c
    hits = {(r["actor"],r["sequence"]) for r in rows(gameplay) if CONTACT.intersection(json.loads(r["functions"]))}
    results, attempted = {}, set()
    for index in sorted(runs.glob("*/index.csv")):
        for record in rows(index):
            if record["lost"]!="0" or record["placed"]!="yes":
                continue
            data = None
            for side in "12":
                actor = record["p"+side]
                if actor not in ACTORS:
                    continue
                chain = [s.strip() for s in record["chain"+side].split(">")]
                for names in attacks(actor,chain,hits):
                    key = actor,names
                    if key in results or key in attempted:
                        continue
                    attempted.add(key)
                    path = index.parent/(record["name"]+".csv")
                    if path.parent!=index.parent or not path.is_file():
                        continue
                    if data is None:
                        data = list(rows(path))
                    body = {"oldobi":"obiold","vader":"darthvader","jedik":"jdknight_a","jedib":"jdbrute_b",
                            "jedip":"padwfem","jedis":"jdsniper","gbguard":"grievbguard"}.get(ACTORS[actor],ACTORS[actor])
                    parts = timeline(data,side,names,by_name,body,bind)
                    if not parts:
                        continue
                    count = sum(len(p["samples"]) for p in parts)
                    if count<2:
                        continue
                    detail = dict(model="native_"+body,family=ACTORS[actor],moves=names,parts=parts,frames=count,
                                  recording=path.relative_to(runs).as_posix(),side=side)
                    digest = hashlib.sha256(json.dumps(detail, sort_keys=True,allow_nan=False).encode()).hexdigest()
                    results[key] = dict(detail,sha256=digest,path="replay/"+digest,clip=" > ".join(names),
                                        seconds=(count-1)/60,paired=False)
                    if len(results)%50==0:
                        print("Recorded motions",len(results),flush=True)
    print("Recorded",len(results),"of",len(attempted))
    return list(results.values())


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    for key in ("gameplay","runs","output","extracted","cache"):
        parser.add_argument(key,type=Path)
    args=parser.parse_args()
    game=Game(str(args.extracted),str(args.cache))
    try:
        found=collect(args.gameplay,args.runs,args.output,game)
    finally:
        game.close()
    if not found:
        raise ValueError("No matching recordings")
    (args.output/"combos.json").write_text(json.dumps(found,separators=(",",":"),allow_nan=False),encoding="utf-8")
