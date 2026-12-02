"""Fidelity audit: how close game screenshots are to the Blender renders of the same cameras.
  py audit_image_match.py <ref_dir> <shots_dir> [<shots_dir> ...]
Reference: <ref_dir>/ref_NN.png (tools/render_ref.py). Shots: <shots_dir>/NN.jpg (tools/audit_shots.sh).
Both are reduced to 32 x 18 block means, so small camera differences and texture detail drop out; reported per
shot set: the mean absolute difference of the blocks (0-255), the mean signed difference per channel (a cast or a
brightness offset) and the difference in saturation."""
import sys, os, glob
import numpy as np
from PIL import Image
ref = sys.argv[1]
def blocks(p):
    return np.asarray(Image.open(p).convert("RGB").resize((32, 18), Image.BOX)).astype(np.float64)
names = sorted(os.path.basename(f)[4:6] for f in glob.glob(os.path.join(ref, "ref_*.png")))
R = {n: blocks(os.path.join(ref, "ref_%s.png" % n)) for n in names}
sat = lambda a: (a.max(-1) - a.min(-1)).mean()
for sd in sys.argv[2:]:
    mad = []; shift = []; ds = []; per = []
    for n in names:
        p = os.path.join(sd, n + ".jpg")
        if not os.path.exists(p):
            continue
        g = blocks(p); d = g - R[n]
        mad.append(np.abs(d).mean()); shift.append(d.mean((0, 1))); ds.append(sat(g) - sat(R[n])); per.append("%s:%.0f" % (n, np.abs(d).mean()))
    print("%-34s shots %2d  mean abs diff %5.1f  game minus Blender RGB %s  saturation %+5.1f   per shot %s"
          % (os.path.basename(sd.rstrip("/\\")), len(mad), np.mean(mad), np.round(np.mean(shift, 0), 1), np.mean(ds), " ".join(per)))
