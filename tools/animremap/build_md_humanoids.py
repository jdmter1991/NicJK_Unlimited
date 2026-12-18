#!/usr/bin/env python3
"""
build_md_humanoids.py - pack MovieDuels' character humanoids into one pk3 for NicJK.

  python build_md_humanoids.py <MD_Assets2.pk3> <stock assets1.pk3> <out zz_md_humanoids.pk3>

Copies every models/players/_humanoid_<name>/ folder of MovieDuels' MD_Assets2.pk3 unchanged (its GLA,
animation.cfg, animevents.cfg and other files), each folder staying its own independent humanoid. MovieDuels' own
models/players/_humanoid/ is NOT copied: it would replace the standard Jedi Academy humanoid.

For each folder the GLA's bones are compared with the stock humanoid's (names and parents). NicJK draws a player
model with such a folder through a per-model-anims-config.cfg line:
    skeleton MODEL models/players/_humanoid_<name>/<gla name without .gla>
Folders with other bones (MovieDuels' Jabba, super battle droid) are copied too, but the engine only accepts
humanoid-bone skeleton files for player models. The pk3 is written to a temporary file and renamed when complete.
"""
import os, re, struct, sys, zipfile


def skeleton(head):
    if head[:4] != b"2LGA":
        return None
    numFrames, ofsFrames, numBones = struct.unpack_from("<iii", head, 76)
    bones = []
    for i in range(numBones):
        o = 100 + struct.unpack_from("<i", head, 100 + 4 * i)[0]
        bones.append((head[o:o + 64].split(b"\0")[0].lower(), struct.unpack_from("<i", head, o + 68)[0]))
    return numFrames, bones


def main():
    md, stock, out = sys.argv[1], sys.argv[2], sys.argv[3]
    zs = zipfile.ZipFile(stock)
    ref = skeleton(zs.open("models/players/_humanoid/_humanoid.gla").read(70000))[1]
    zin = zipfile.ZipFile(md)
    folders = {}
    for i in zin.infolist():
        m = re.match(r"models/players/(_humanoid_[^/]+)/.+", i.filename, re.I)
        if m and not i.filename.endswith("/"):
            folders.setdefault(m.group(1).lower(), []).append(i)
    tmp = out + ".tmp"
    names = set()
    with zipfile.ZipFile(tmp, "w", zipfile.ZIP_DEFLATED, compresslevel=6) as zout:
        for f in sorted(folders):
            note = "no GLA"
            for i in folders[f]:
                name = i.filename.lower() if i.filename.lower().startswith("models/players/") else i.filename
                # folder and file names in lower case, as the cfg lines are written
                name = "models/players/%s/%s" % (f, i.filename.split("/", 3)[3])
                assert name.lower() not in names, "duplicate " + name
                names.add(name.lower())
                data = zin.read(i.filename)
                zout.writestr(zipfile.ZipInfo(name, i.date_time), data, zipfile.ZIP_DEFLATED)
                if name.lower().endswith(".gla"):
                    s = skeleton(data[:70000])
                    if s:
                        note = "%s: %d frames, %d bones, %s" % (name.split("/")[-1], s[0], len(s[1]),
                                                               "humanoid bones" if s[1] == ref else "OTHER bones (not usable for player models)")
                        assert s[0] <= 65535
            cfg = any(i.filename.lower().endswith("/animation.cfg") for i in folders[f])
            print("%-22s %d files, %s%s" % (f, len(folders[f]), note, "" if cfg else ", NO animation.cfg"))
    with zipfile.ZipFile(tmp) as zt:
        assert zt.testzip() is None
        assert not any(n.lower().startswith("models/players/_humanoid/") for n in zt.namelist())
    os.replace(tmp, out)
    print("wrote %s: %d folders, %.0f MB" % (out, len(folders), os.path.getsize(out) / 1e6))


if __name__ == "__main__":
    main()
