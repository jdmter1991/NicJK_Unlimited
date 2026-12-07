"""The source scene's fog box for the renderer's distance haze: maps/<mapname>.tfog.
  py write_tfog.py <naboo_config.json> <game dir> <mapname>
The source's height fog (naboo_config.json source_fog, a Principled Volume in a box) fills only that box: a mountain
backdrop 18 km away is greyed by the 4 - 5 km of its view ray inside the box and keeps its painted detail beyond it.
The renderer's haze counted the whole distance, so the far backdrops faded to flat pale bands on the side where they
stand farthest (the left of the loading-screen view). With this file it counts only the part of the view ray inside
the box (r_tworldHazeBox, tworld.frag).
File: "TFOG", version 1, then the box in source metres as 6 floats: x min, y min, z min, x max, y max, z max."""
import sys, os, json, struct
cfg = json.load(open(sys.argv[1], encoding="utf-8"))
game, mapname = sys.argv[2], sys.argv[3]
fog = cfg.get("source_fog")
if not fog or "box_m" not in fog:
    print("no source_fog.box_m in the config: no .tfog written"); sys.exit(0)
b = [float(v) for v in fog["box_m"]]
out = os.path.join(game, "maps", mapname + ".tfog")
with open(out, "wb") as f:
    f.write(struct.pack("<4sI6f", b"TFOG", 1, *b))
print("wrote", out, "box", b)
