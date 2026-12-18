"""
glm_lod_apply.py - write rebuilt player model LODs (from glm_lod_all.py) into the original pk3s, with backups.

  py glm_lod_apply.py <GameData folder> <glm_lod_all output folder> <backup folder> [--dry]

For each pk3 that holds a rebuilt model.glm: the pk3 is copied to <backup>/<base|nicjk>/<name> (once; an existing
backup is never overwritten), then rewritten with every entry unchanged except the rebuilt model.glm files (same
compression per entry, same order). The official game archives (any pk3 with "assets" in its name) are skipped: their
checksums must match pure servers. A pk3 is only replaced after the new file reads back and its rebuilt models parse.
"""
import os, sys, json, shutil, zipfile, collections
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import glm_lod as G


def main():
    gd, src, bak = sys.argv[1], sys.argv[2], sys.argv[3]
    dry = "--dry" in sys.argv
    summary = json.load(open(os.path.join(src, "lod_summary.json")))
    byPk3 = collections.defaultdict(list)
    for name, e in summary.items():
        if "after" in e and "assets" not in e["pk3"].lower():
            byPk3[(e["folder"], e["pk3"])].append(e)
    done = []
    for (folder, pk3), entries in sorted(byPk3.items()):
        path = os.path.join(gd, folder, pk3)
        repl = {}
        for e in entries:
            f = os.path.join(src, e["pk3"], e["path"].replace("/", os.sep))
            repl[e["path"]] = open(f, "rb").read()
        print("%s/%s: %d models%s" % (folder, pk3, len(repl), " (dry run)" if dry else ""), flush=True)
        if dry:
            continue
        bdir = os.path.join(bak, folder)
        os.makedirs(bdir, exist_ok=True)
        bpath = os.path.join(bdir, pk3)
        if not os.path.exists(bpath):
            shutil.copy2(path, bpath)
        tmp = path + ".lodtmp"
        with zipfile.ZipFile(bpath) as zin, zipfile.ZipFile(tmp, "w") as zout:
            for info in zin.infolist():
                data = repl.get(info.filename, None)
                if data is None:
                    data = zin.read(info.filename)
                zi = zipfile.ZipInfo(info.filename, info.date_time)
                zi.compress_type = info.compress_type
                zi.external_attr = info.external_attr
                zout.writestr(zi, data)
        # read back: every entry present, rebuilt models parse with their new level counts
        with zipfile.ZipFile(tmp) as zt, zipfile.ZipFile(bpath) as zo:
            assert sorted(zt.namelist()) == sorted(zo.namelist())
            for e in entries:
                g = G.parse(zt.read(e["path"]))
                assert len(g["lods"]) == len(e["after"]), e["path"]
        os.replace(tmp, path)
        done.append("%s/%s" % (folder, pk3))
    print("rewritten:", len(done))


if __name__ == "__main__":
    main()
