#!/bin/bash
# The far and backdrop objects' materials (dump/extras/far.json: palace backdrop towers, backdrop buildings, cliffs,
# canal foundations) baked like every other layered material. They were drawn as their plain texture times a tint;
# the source builds their colour from the same formulas as the city's buildings (the palace backdrop tower came out
# at half its colour). Run once after a new export, before the cook:
#   bash tools/bake_far_materials.sh <blender.exe> <file.blend>
# color graphs of the far materials -> bake in export/far_bake -> merged into export/city/dump/baked (baked.json).
set -e
B="$1"; F="$2"; R="$(pwd)"; W="$R/export/far_bake"
mkdir -p "$W/dump"
py - <<'PY'
import json
d = json.load(open("export/city/dump/extras/far.json", encoding="utf-8")); M = d["materials"]
names = [k for k, v in M.items() if v.get("cls") == "opaque"]
open("export/far_bake/names.txt", "w", encoding="utf-8").write("\n".join(names) + "\n")
json.dump(M, open("export/far_bake/dump/materials.json", "w", encoding="utf-8")); print("far materials to look at:", len(names))
PY
"$B" -b --factory-startup --disable-autoexec "$F" --python tools/color_graphs.py -- "$(cygpath -w "$W/color_graphs.json")" "$(cygpath -w "$W/names.txt")" "$(cygpath -w "$R/export/city/dump/textures_all")" 2>&1 | grep "^CG" || true
cp export/city/pbr_survey.json "$W/" 2>/dev/null || echo "{}" > "$W/pbr_survey.json"
( cd "$W/dump" && powershell -NoProfile -Command "foreach (\$d in 'textures_all','textures','textures_pbr') { if (-not (Test-Path \$d)) { New-Item -ItemType Junction -Path \$d -Target (Resolve-Path ('..\..\city\dump\' + \$d)).Path | Out-Null } }" )
py tools/bake_materials.py export/far_bake $( [ -f "$W/dump/baked/baked.json" ] && echo --changed ) 2>&1 | grep "\"baked\"\|materials_with_bake\|failed" || true
py - <<'PY'
import json, shutil, os, glob
far = json.load(open("export/far_bake/dump/baked/baked.json")); main = json.load(open("export/city/dump/baked/baked.json"))
city = json.load(open("export/city/color_graphs.json"))["materials"]      # the city's own bake wins for its materials
add = 0
for k, v in far.items():
    if k not in city and main.get(k) != v: main[k] = v; add += 1
n = 0
for p in glob.glob("export/far_bake/dump/baked/*.png"):
    dst = os.path.join("export/city/dump/baked", os.path.basename(p))
    if not os.path.exists(dst) or os.path.getmtime(p) > os.path.getmtime(dst): shutil.copy(p, dst); n += 1
json.dump(main, open("export/city/dump/baked/baked.json", "w"), indent=1); print("entries added or changed", add, "textures copied", n)
PY
