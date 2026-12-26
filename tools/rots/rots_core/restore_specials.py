"""Produce a reversible special-move fix for the existing ROTS-on-JA packs.

The old exporter kept JA frames at the front. Check bone data, including tags,
before reusing them. Only appended ROTS-on-JA sets qualify. No native rigs,
models or per-model bindings are touched. This tool writes a new archive.
The default is a small config overlay. --exact-ja also restores guard blends
and confines the appended library’s joint interpolation to its own frames.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import struct
import zipfile

import numpy as np
from . import ghoul2, ja, ja_nicjk

# JA moves with input, impulses, rotations, kicks or follow-ups timed by the
# game. Include the four dodges used by roll-stab. Preserve ordinary swings.
SPECIAL = frozenset("BOTH_" + suffix for suffix in """
A2_STABBACK1 ATTACK_BACK CROUCHATTACKBACK1 ROLL_STAB
FORCELEAP2_T__B_ LUNGE2_B__T_ JUMPFLIPSLASHDOWN1 JUMPFLIPSTABDOWN
JUMPATTACK6 JUMPATTACK7 ARIAL_LEFT ARIAL_RIGHT ARIAL_F1
CARTWHEEL_LEFT CARTWHEEL_RIGHT BUTTERFLY_FL1 BUTTERFLY_FR1
BUTTERFLY_LEFT BUTTERFLY_RIGHT FJSS_TR_BL FJSS_TL_BR
SPINATTACK6 SPINATTACK7 ALORA_SPIN_SLASH
STABDOWN STABDOWN_DUAL STABDOWN_STAFF
A7_KICK_F A7_KICK_B A7_KICK_R A7_KICK_L A7_KICK_S A7_KICK_BF A7_KICK_BF_STOP
A7_KICK_RL A7_KICK_F_AIR A7_KICK_B_AIR A7_KICK_R_AIR A7_KICK_L_AIR
A7_HILT A6_SABERPROTECT A7_SOULCAL A1_SPECIAL A2_SPECIAL A3_SPECIAL A6_FB A6_LR
FLIP_ATTACK7 FLIP_HOLD7 FLIP_LAND FORCELONGLEAP_START FORCELONGLEAP_ATTACK FORCELONGLEAP_LAND
ROLL_B ROLL_F ROLL_L ROLL_R
""".split())


def span_check(original, model, stock, names):
    if (model.names != original.names or model.parents != original.parents
            or not np.array_equal(model.base,original.base)):
        raise ValueError("Not a JA skeleton with common joints")
    bones = [i for i,n in enumerate(original.names) if n not in ("ltail","rtail")]
    for name in sorted(names):
        start, count, _, fps = stock[name]
        if start<0 or count<=0 or not fps or start+count>min(len(original.packed),len(model.packed)):
            raise ValueError("Invalid JA span "+name)
        frames = slice(start,start+count)
        if not np.array_equal(original.packed[frames][:,bones], model.packed[frames][:,bones]):
            raise ValueError("Stock pose missing for "+name+" on "+model.name)


def replace_frames(text,stock,names):
    rows = []
    for line in text.splitlines():
        bits=line.split("//")[0].split()
        if bits and bits[0] in names:
            line=ja.numbers_line(bits[0],*stock[bits[0]])
        rows.append(line)
    out="\n".join(rows)+"\n"
    check=ja.read_animations(out)
    if any(check[n]!=stock[n] for n in names):
        raise ValueError("Failed to restore animation.cfg")
    return out


def key(line):
    tokens=line.split("//")[0].split()
    return tokens[0].upper() if tokens else ""


def events(text, names):
    heading=None
    selected={"UPPEREVENTS":[],"LOWEREVENTS":[]}
    for line in text.splitlines():
        token=key(line)
        if token in selected:
            heading=token
        elif token=="}":
            heading=None
        elif token in names:
            if heading is None:
                raise ValueError("Missing event section")
            selected[heading].append(line)
    return selected


def restore_events(text, vanilla, names):
    wanted=events(vanilla,names)
    out=[]
    heading=None
    for line in text.splitlines():
        token=key(line)
        if token in names:
            continue
        if token in wanted:
            heading=token
        if token=="}" and heading:
            out.extend(wanted[heading])
            heading=None
        out.append(line)
    result="\n".join(out)+"\n"
    if events(result,names)!=wanted:
        raise ValueError("Mismatched event block")
    return result


# Default guard contributes to the blend into a special and to recovery.
READY = frozenset("""
BOTH_SABERFAST_STANCE BOTH_STAND2 BOTH_SABERSLOW_STANCE
BOTH_SABERDUAL_STANCE BOTH_SABERSTAFF_STANCE
""".split())


def split_sampling(raw, original, model):
    """Change only the sampling flags. Keep the existing compressed pool and indices."""
    count = len(original.names)
    start = len(original.packed)
    if start >= len(model.packed) or count != len(model.names):
        raise ValueError("Missing appended library")
    data = bytearray(raw)
    offsets = struct.unpack_from("<%di" % count, raw, 100)
    expected = []
    for i, offset in enumerate(offsets):
        at = 100 + offset + 64
        flags, = struct.unpack_from("<I", raw, at)
        if flags != model.flags[i] or (flags & ~ghoul2.TURN_AT_JOINT) != original.flags[i]:
            raise ValueError("Unrecognized bone flags on " + model.names[i])
        value = ghoul2.joint_suffix(flags, start) if flags & ghoul2.TURN_AT_JOINT else flags
        expected.append(value)
        struct.pack_into("<I", data, at, value)
    parsed = ghoul2.SkeletonFile.read(data)
    if (parsed.flags != expected or parsed.names != original.names
            or not np.array_equal(parsed.packed, model.packed)
            or not np.array_equal(parsed.base, original.base)):
        raise ValueError("Pose or skeleton data changed")
    return bytes(data)


def put(archive,path,text):
    info=zipfile.ZipInfo(path)
    info.compress_type=zipfile.ZIP_DEFLATED
    archive.writestr(info,text.encode("latin1"))


def create(base,pack,destination,exact_ja=False):
    if pack.resolve()==destination.resolve() or destination.exists() or destination.with_suffix(".json").exists():
        raise FileExistsError(destination)
    original=base.humanoid().file
    stock=ja.read_animations(base.text(ja.HUMANOID+"animation.cfg"))
    vanilla=base.text(ja.HUMANOID+"animevents.cfg")
    data={}
    with zipfile.ZipFile(pack) as source:
        for path in sorted(source.namelist()):
            if not re.fullmatch("models/players/_humanoid_rots_[a-z0-9_]+/_humanoid.gla",path):
                continue
            prefix=path.rsplit("/",1)[0]+"/"
            metadata=json.loads(source.read(prefix+"rots_source.json"))
            if metadata["made"]["command"]!="ja":
                raise ValueError("Not a JA pack")
            text=source.read(prefix+"animation.cfg").decode("latin1")
            cfg=ja.read_animations(text)
            current=source.read(prefix+"animevents.cfg").decode("latin1")
            reference = dict(stock)
            required = SPECIAL.intersection(stock, cfg)
            if exact_ja:
                required = required | READY.intersection(stock, cfg)
                # Independent NicJK guard and expanded Force bindings stay as supplied.
                # Three aliases inherit ordinary JA playback in the JA combat branch.
                for alias in ("BOTH_A1_SPECIAL_YODA", "BOTH_SABERTAVION_STANCE",
                              "BOTH_SABERDESANN_STANCE"):
                    if alias in cfg:
                        reference[alias] = stock[ja_nicjk.ALIKE[alias][0]]
                        required = required | {alias}
            names = {n for n in required if cfg[n] != reference[n]}
            raw = source.read(path)
            model = ghoul2.SkeletonFile.read(raw)
            span_check(original, model, reference, required)
            manifest = dict(checked=len(required), restored={
                n: {"previous": cfg[n], "ja": reference[n]} for n in sorted(names)})
            if exact_ja:
                manifest["joint_from"] = len(original.packed)
                manifest["gla_before"] = hashlib.sha256(raw).hexdigest()
            data[prefix] = (replace_frames(text, reference, names),
                            restore_events(current, vanilla, required), manifest)
            print(prefix.split("/")[-2],"restored",len(names),"verified",len(required),flush=True)
    if not data:
        raise ValueError("No compatible JA ROTS sets")
    destination.parent.mkdir(exist_ok=True,parents=True)
    # Reopen input to keep the peak working set independent of the number of characters.
    with zipfile.ZipFile(pack) as source, zipfile.ZipFile(destination, "x") as archive:
        for prefix, (cfg, ev, manifest) in data.items():
            put(archive, prefix+"animation.cfg", cfg)
            put(archive, prefix+"animevents.cfg", ev)
            if exact_ja:
                name = prefix + "_humanoid.gla"
                raw = source.read(name)
                if hashlib.sha256(raw).hexdigest() != manifest["gla_before"]:
                    raise ValueError("Source changed during export")
                output = split_sampling(raw, original, ghoul2.SkeletonFile.read(raw))
                manifest["gla_after"] = hashlib.sha256(output).hexdigest()
                info = zipfile.ZipInfo(name)
                archive.writestr(info, output, compress_type=zipfile.ZIP_DEFLATED, compresslevel=3)
    with zipfile.ZipFile(destination) as out:
        if out.testzip():
            raise ValueError("Archive verification failed")
    with pack.open("rb") as f:
        source_sha=hashlib.file_digest(f,"sha256").hexdigest()
    result={"exact_ja":exact_ja,"input":pack.name,"input_sha256":source_sha,"output_sha256":hashlib.sha256(destination.read_bytes()).hexdigest(),
            "folders":{k:v[2] for k,v in data.items()}}
    destination.with_suffix(".json").write_text(json.dumps(result,indent=2),encoding="utf-8")
    return result


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("base",type=Path)
    parser.add_argument("pack",type=Path)
    parser.add_argument("destination",type=Path)
    parser.add_argument("--exact-ja", action="store_true", help="restore stock guard and sampling too")
    args=parser.parse_args()
    base=ja.JaBase(str(args.base))
    try:
        create(base,args.pack,args.destination,args.exact_ja)
    finally:
        base.close()
