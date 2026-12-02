"""Fidelity audit, texture pixels: every game texture (BC7 .dds) decoded and compared with the PNG it was made from,
and each PNG that is a plain copy of a source image compared with that source image.
  py audit_textures.py <game_dir> <export_dir> <out.json> [scratch_dir]
Stages:  source image (dump/textures_all, textures, textures_pbr; written by Blender from the .blend's images)
         -> cooked PNG (<game>/textures/naboo/<name>.png, a copy or a bake)
         -> BC7 DDS (<game>/textures/naboo/<name>.dds, texconv)
Values are compared as stored (display space, 0-255): mean absolute difference per channel, the mean signed shift
per channel (a colour cast shows as a shift, noise does not) and the largest block-mean difference (16 x 16 blocks).
"""
import sys, os, json, subprocess, shutil, tempfile, time
import numpy as np
from PIL import Image

Image.MAX_IMAGE_PIXELS = None
game, ed, outp = sys.argv[1:4]
scratch = sys.argv[4] if len(sys.argv) > 4 else tempfile.mkdtemp(prefix="audtex_")
HERE = os.path.dirname(os.path.abspath(__file__))
TEXCONV = os.path.normpath(os.path.join(HERE, "..", "external", "texconv", "texconv.exe"))
d = os.path.join(game, "textures", "naboo")
os.makedirs(scratch, exist_ok=True)
t0 = time.time()
dds = sorted(f for f in os.listdir(d) if f.lower().endswith(".dds"))
# decode all in a few texconv calls (first mip only, to PNG)
lst = os.path.join(scratch, "_list.txt")
open(lst, "w").write("\n".join(os.path.join(d, f) for f in dds))
rc = subprocess.run([TEXCONV, "-nologo", "-ft", "png", "-f", "R8G8B8A8_UNORM", "-m", "1", "-y", "--ignore-srgb", "-o", scratch, "-flist", lst],
                    stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode
print("texconv decode exit", rc, "%.0f s" % (time.time() - t0), flush=True)
src_dirs = [os.path.join(ed, "dump", s) for s in ("textures_all", "textures", "textures_pbr", "extras", "baked", "ground")]


def load(p):
    return np.asarray(Image.open(p).convert("RGBA")).astype(np.float32)


def cmp(a, b):
    if a.shape != b.shape:
        return {"size_differs": [list(a.shape[:2]), list(b.shape[:2])]}
    df = a - b
    h, w = a.shape[:2]; bh, bw = max(h // 16, 1), max(w // 16, 1)
    blk = np.abs(df[:bh * 16, :bw * 16, :3].reshape(bh, 16, bw, 16, 3).mean((1, 3))).max() if h >= 16 and w >= 16 else float(np.abs(df[..., :3].mean((0, 1))).max())
    return {"mad_rgb": [round(float(v), 3) for v in np.abs(df[..., :3]).mean((0, 1))], "shift_rgb": [round(float(v), 3) for v in df[..., :3].mean((0, 1))],
            "mad_a": round(float(np.abs(df[..., 3]).mean()), 3), "shift_a": round(float(df[..., 3].mean()), 3), "max_block_rgb": round(float(blk), 2)}


rows = {}
for k, f in enumerate(dds):
    base = f[:-4]
    png = os.path.join(d, base + ".png"); dec = os.path.join(scratch, base + ".png")
    r = {}
    if not os.path.exists(dec):
        r["dds_decode"] = "failed"
    elif not os.path.exists(png):
        r["png"] = "missing"
    else:
        a = load(png)
        r["dds_vs_png"] = cmp(load(dec), a)
        r["size"] = [a.shape[1], a.shape[0]]
        for sd in src_dirs:
            sp = None
            for cand in os.listdir(sd) if False else ():
                pass
            sp = os.path.join(sd, base + ".png")
            if os.path.exists(sp):
                s = load(sp)
                r["png_vs_source"] = cmp(a, s); r["source"] = os.path.relpath(sp, ed)
                break
    rows[base] = r
    if (k + 1) % 400 == 0:
        print("  %d of %d, %.0f s" % (k + 1, len(dds), time.time() - t0), flush=True)
json.dump(rows, open(outp, "w"), indent=0)
dv = [r["dds_vs_png"] for r in rows.values() if "dds_vs_png" in r and "mad_rgb" in r["dds_vs_png"]]
sv = [r["png_vs_source"] for r in rows.values() if "png_vs_source" in r and "mad_rgb" in r["png_vs_source"]]
sm = lambda L, k: float(np.mean([max(abs(x) for x in v[k]) for v in L])) if L else None
print(json.dumps({"dds": len(dds), "compared_dds_png": len(dv), "dds_mad_rgb_mean": sm(dv, "mad_rgb"), "dds_shift_rgb_mean": sm(dv, "shift_rgb"),
                  "dds_shift_over_1": sum(1 for v in dv if max(abs(x) for x in v["shift_rgb"]) > 1.0),
                  "dds_alpha_shift_over_4": sum(1 for v in dv if abs(v["shift_a"]) > 4.0),
                  "png_with_same_named_source": len(sv), "png_identical_to_source": sum(1 for v in sv if max(v["mad_rgb"]) == 0 and v["mad_a"] == 0),
                  "png_source_shift_over_1": sum(1 for v in sv if max(abs(x) for x in v["shift_rgb"]) > 1.0),
                  "size_differs": sum(1 for r in rows.values() for k in ("dds_vs_png", "png_vs_source") if k in r and "size_differs" in r[k]),
                  "seconds": round(time.time() - t0)}))
