"""
glm_lod_all.py - plan and build proper LOD chains for every player model in the game install (dry run).

  py glm_lod_all.py <GameData folder> <output folder>

For every models/players/<name>/model.glm (the pk3 that wins, as the game loads them: base, then the mod folder,
alphabetical), the plan of glm_lod.py is applied. Rebuilt models are written to <output>/<pk3 name>/<path inside>,
with a summary in <output>/lod_summary.json. Nothing in the game install is changed.
"""
import os, sys, glob, json, re, zipfile, time, traceback
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import glm_lod as G


def winning_models(gd):
    index = {}
    for folder in ("base", "nicjk"):
        for pk in sorted(glob.glob(os.path.join(gd, folder, "*.pk3")), key=lambda p: os.path.basename(p).lower()):
            try:
                z = zipfile.ZipFile(pk)
            except Exception:
                continue
            for n in z.namelist():
                m = re.match(r"models/players/([^/]+)/model\.glm$", n.lower())
                if m:
                    index[m.group(1)] = (pk, n)
    return index


def main():
    gd, out = sys.argv[1], sys.argv[2]
    os.makedirs(out, exist_ok=True)
    summary = {}
    sp = os.path.join(out, "lod_summary.json")
    if os.path.exists(sp):
        summary = json.load(open(sp))
    models = winning_models(gd)
    for name, (pk, n) in sorted(models.items()):
        if name in summary and "error" not in summary[name]:
            continue
        t0 = time.time()
        try:
            data = zipfile.ZipFile(pk).read(n)
            g = G.parse(data)
            keep, gen, r = G.plan(g)
            entry = dict(pk3=os.path.basename(pk), folder=os.path.basename(os.path.dirname(pk)), path=n,
                         before=G.counts(g), keep=keep, generate=[round(x, 3) for x in gen])
            if gen:
                lods, keep, gen, r = G.build(g)
                outData = G.write(g, lods)
                g2 = G.parse(outData)
                for a, b in zip(g["lods"][0], g2["lods"][0]):
                    assert a["verts"] == b["verts"] and a["tcs"] == b["tcs"] and (a["tris"] == b["tris"]).all() and a["brefs"] == b["brefs"]
                dst = os.path.join(out, os.path.basename(pk), n.replace("/", os.sep))
                os.makedirs(os.path.dirname(dst), exist_ok=True)
                open(dst, "wb").write(outData)
                entry["after"] = G.counts(g2)
            entry["seconds"] = round(time.time() - t0, 1)
        except Exception as e:
            entry = dict(pk3=os.path.basename(pk), path=n, error="%s: %s" % (type(e).__name__, e), trace=traceback.format_exc()[-600:])
        summary[name] = entry
        json.dump(summary, open(sp, "w"), indent=1)
        print(name, entry.get("before"), "->", entry.get("after", "unchanged"), entry.get("error", ""), flush=True)


if __name__ == "__main__":
    main()
