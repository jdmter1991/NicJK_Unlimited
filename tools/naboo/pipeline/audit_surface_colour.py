"""Fidelity audit: the surface colour the game draws against the source's, view by view.
  py audit_surface_colour.py <blender_pass_dir> <game_shots_dir> <out.json> [sheet_dir]
blender_pass_dir: EXR passes of the source from a camera list (tools/audit_light.py; uses Diffuse Color, Position).
game_shots_dir:   screenshots of the same cameras with r_tworldView 1 (tools/audit_shots.sh, the same order).
Both show surface colour without light, so a wrong texture, tint, UV scale or layer shows here and nowhere else.
Per view: the game picture is shifted by up to 6 pixels (of 480) to the best fit; a view whose pictures do not
correlate (the camera did not land) is set aside and listed. On the rest, in 16 x 15 blocks of pixels that show
a surface in both: the difference in display values (0-255), the ratio of the linear colours per channel, and the
share of blocks that differ by more than 25 % in level or more than 0.08 in chromaticity.
sheet_dir: side-by-side pictures (source | game | where they differ) of the 16 worst views."""
import sys, os, glob, json
import numpy as np
from PIL import Image
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import exr_read
bd, gd, outp = sys.argv[1:4]; sheets = sys.argv[4] if len(sys.argv) > 4 else None
enc = lambda c: np.where(c <= 0.0031308, c * 12.92, 1.055 * np.maximum(c, 1e-9) ** (1 / 2.4) - 0.055)
dec = lambda c: np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)
E = sorted(glob.glob(os.path.join(bd, "*.exr"))); S = sorted(glob.glob(os.path.join(gd, "*.jpg")), key=lambda q: int(os.path.splitext(os.path.basename(q))[0]))
assert len(E) == len(S), "views: %d source, %d game" % (len(E), len(S))
rows = []; allr = []; bad = []
for vi, (e, s) in enumerate(zip(E, S)):
    c = exr_read.read(e); G = lambda n, ch: np.stack([c["ViewLayer.%s.%s" % (n, x)] for x in ch], -1).astype(np.float64)
    A = np.clip(G("Diffuse Color", "RGB"), 0, 1); P = G("Position", "XYZ"); H, W = A.shape[:2]
    ok = (np.abs(P).max(2) < 1e6) & (A.max(2) > 0.02)
    g = np.asarray(Image.open(s).convert("RGB").resize((W, H), Image.BOX), np.float64) / 255.0
    At = enc(A); best = (1e9, 0, 0)
    for dy in range(-6, 7, 2):
        for dx in range(-6, 7, 2):
            d = np.abs(np.roll(np.roll(g, dy, 0), dx, 1) - At)[ok].mean() if ok.any() else 1e9
            if d < best[0]: best = (d, dx, dy)
    g = np.roll(np.roll(g, best[2], 0), best[1], 1)
    lum = lambda a: a @ np.array([0.2126, 0.7152, 0.0722])
    corr = float(np.corrcoef(lum(At)[ok], lum(g)[ok])[0, 1]) if ok.sum() > 2000 else 0.0
    name = os.path.basename(e)[6:-4]
    if corr < 0.45 or ok.sum() < 0.15 * H * W:
        bad.append({"view": name, "correlation": round(corr, 3), "surface_share": round(float(ok.mean()), 3)}); continue
    gl = dec(g); bh, bw = H // 15, W // 16; nb = 0; off = 0; R = []
    diffmap = np.zeros((H, W), bool)
    for by in range(15):
        for bx in range(16):
            sl = (slice(by * bh, (by + 1) * bh), slice(bx * bw, (bx + 1) * bw)); m = ok[sl]
            if m.mean() < 0.7: continue
            a = A[sl][m].mean(0); b = gl[sl][m].mean(0); nb += 1
            ra = b / np.maximum(a, 1e-4); la, lb = a.sum(), b.sum()
            chroma = np.abs(a / max(la, 1e-6) - b / max(lb, 1e-6)).max()
            R.append(np.concatenate([a, b]))
            if abs(lb / max(la, 1e-6) - 1) > 0.25 or chroma > 0.08:
                off += 1; diffmap[sl] = True
    if not nb: continue
    R = np.array(R); allr.append(R)
    rows.append({"view": name, "blocks": nb, "blocks_off_share": round(off / nb, 3), "mean_abs_255": round(float(np.abs(g - At)[ok].mean() * 255), 2),
                 "game_over_source_linear": [round(float(x), 3) for x in R[:, 3:].mean(0) / np.maximum(R[:, :3].mean(0), 1e-6)], "shift_px": [best[1], best[2]], "correlation": round(corr, 3),
                 "_pics": (At, g, diffmap, ok)})
R = np.concatenate(allr); lv = R[:, 3:].sum(1) / np.maximum(R[:, :3].sum(1), 1e-6)
summary = {"views": len(E), "views_compared": len(rows), "views_set_aside": len(bad), "blocks": int(len(R)),
           "game_over_source_linear_all_blocks": [round(float(x), 3) for x in R[:, 3:].mean(0) / R[:, :3].mean(0)],
           "block_level_ratio_percentiles_5_25_50_75_95": [round(float(x), 3) for x in np.percentile(lv, [5, 25, 50, 75, 95])],
           "blocks_within_10_percent": round(float((np.abs(lv - 1) < 0.10).mean()), 3), "blocks_within_25_percent": round(float((np.abs(lv - 1) < 0.25).mean()), 3),
           "mean_abs_255": round(float(np.mean([r["mean_abs_255"] for r in rows])), 2)}
rows.sort(key=lambda r: -r["blocks_off_share"])
if sheets:
    os.makedirs(sheets, exist_ok=True)
    for r in rows[:16]:
        At, g, dm, ok = r["_pics"]; mk = np.where(dm[..., None], [1.0, 0.2, 0.2], [0.25, 0.25, 0.25]) * ok[..., None]
        row = np.concatenate([np.where(ok[..., None], At, 0), g, mk], 1)
        Image.fromarray((np.clip(row, 0, 1) * 255).astype(np.uint8)).save(os.path.join(sheets, "%s.jpg" % r["view"]), quality=90)
for r in rows: r.pop("_pics", None)
json.dump({"summary": summary, "set_aside": bad, "views": rows}, open(outp, "w"), indent=1)
print(json.dumps(summary, indent=1)); print("worst views:", [(r["view"], r["blocks_off_share"]) for r in rows[:10]])
