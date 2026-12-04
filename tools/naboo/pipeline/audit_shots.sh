#!/bin/bash
# Screenshots of the Naboo test install from fixed cameras, no bots, no HUD, no cursor: for before / after pairs.
#   audit_shots.sh <tag> <cams.json> [renderer_dll] [tsky_file]
# cams.json: [{"pos": [x, y, z], "yaw": deg, "down": 0|1, "pre": "console commands before the shot", "noshot": 1}, ...]  game units; down = 1 looks straight down (the
# pitch is held against its stop, so it does not depend on the frame rate); otherwise the view is level.
# AUDIT_CMDS="cvar value; ..." in the environment: extra console commands before the shots.
# AUDIT_SET="+set cvar value ..." in the environment: extra start-up settings (latched cvars such as r_bloom).
# AUDIT_PLAYER=1 in the environment: joins the game and shoots in third person (how player models are lit).
# Output: naboo/export/audit/shots_<tag>/NN.jpg. The renderer and .tsky given are used for the run and put back after.
TAG=$1; CAMS=$(realpath "$2"); RDLL=$3; TSKY=$4; [ -n "$RDLL" ] && RDLL=$(realpath "$RDLL"); [ -n "$TSKY" ] && TSKY=$(realpath "$TSKY")
R="/e/jedi academy modding archive/TaystJK_AI_Claude_Code_improvements"; D="$R/devgame_naboo"; O="$R/naboo/export/audit/shots_$TAG"
mkdir -p "$O"; rm -f "$O"/*.jpg
py - "$CAMS" "$D/nicjk/audit_shots.cfg" <<'PY'
import json, sys
C = json.load(open(sys.argv[1])); L = []
for i, c in enumerate(C):
    x, y, z = c["pos"]; nxt = "vstr a%d" % (i + 1) if i + 1 < len(C) else "wait 50; quit"
    look = "+lookdown; wait 220; -lookdown; wait 10; " if c.get("down") else "centerview; wait 30; "
    shot = "" if c.get("noshot") else "viewpos; wait 2; screenshot; wait 30; "
    L.append('set a%d "setviewpos %d %d %d %d; wait 40; %s%swait 150; %s%s"' % (i, x, y, z, c.get("yaw", 90), look, c.get("pre", ""), shot, nxt))
import os
if os.environ.get("AUDIT_PLAYER"):      # a player in third person instead of a free camera: how models are lit
    L.append('set go "com_maxfps 125; r_tworldLight 1; wait 1500; team f; wait 900; cg_thirdPerson 1; cg_thirdPersonRange 110; cg_draw2D 0; cg_drawCrosshair 0; con_notifytime 0; cg_fov 90; wait 300; ui_openmenu none_x; wait 20; vstr a0"')
else:
    L.append('set go "com_maxfps 125; r_tworldLight 1; ' + os.environ.get("AUDIT_CMDS", "") + ' wait 1500; team s; wait 600; noclip; cg_thirdPerson 0; cg_draw2D 0; cg_drawCrosshair 0; con_notifytime 0; cg_fov 90; wait 300; ui_openmenu none_x; wait 20; vstr a0"')
L.append("vstr go")
open(sys.argv[2], "w").write("\n".join(L) + "\n")
PY
cd "$D" || exit 1
[ -n "$RDLL" ] && { cp rd-vulkant_x86_64.dll /tmp/audit_rd_keep.dll; cp "$RDLL" rd-vulkant_x86_64.dll; }
[ -n "$TSKY" ] && { cp nicjk/maps/naboo_theed.tsky /tmp/audit_tsky_keep.tsky; cp "$TSKY" nicjk/maps/naboo_theed.tsky; }
mkdir -p nicjk/gfx/menus
py -c "
from PIL import Image
Image.new('RGBA',(64,64),(0,0,0,0)).save('nicjk/gfx/menus/cursor1.tga')
for n in ('cursor2','cursor3'): Image.new('RGB',(32,32),(0,0,0)).save('nicjk/gfx/menus/'+n+'.jpg')"
# (other sessions keep their own shots in nicjk/screenshots: only the shots this run writes are collected, none are deleted)
MARK=$(mktemp); touch "$MARK"; sleep 1
cp nicjk/nicjk.cfg /tmp/audit_cfg_keep.cfg       # settings given for one run must not stay in the test install's config
timeout 600 ./nicjk.x86_64.exe +set fs_basepath "E:\jedi academy modding archive\Jedi Academy TaystJK_AI test\GameData" +set fs_homepath "$(cygpath -w "$D")" +set fs_game nicjk \
  +set cl_renderer rd-vulkant +set r_mode -1 +set r_fullscreen 0 +set r_customwidth 1920 +set r_customheight 1080 +set net_port 29181 +set logfile 2 \
  +set auditshots_tag 1 $AUDIT_SET +devmap ${AUDIT_MAP:-naboo_theed} +exec audit_shots.cfg > /dev/null 2>&1
rm -f nicjk/gfx/menus/cursor1.tga nicjk/gfx/menus/cursor2.jpg nicjk/gfx/menus/cursor3.jpg
cp /tmp/audit_cfg_keep.cfg nicjk/nicjk.cfg
[ -n "$RDLL" ] && cp /tmp/audit_rd_keep.dll rd-vulkant_x86_64.dll
[ -n "$TSKY" ] && cp /tmp/audit_tsky_keep.tsky nicjk/maps/naboo_theed.tsky
# Where the camera really was at each shot (the game's "viewpos": eye position and yaw). The game moves a camera
# that it is told to put too close to something, and under load it can settle elsewhere: reference renders are
# made from these positions (tools/cams_from_viewpos.py), not from the requested ones.
SHOTS=$(find nicjk/screenshots -maxdepth 1 -name "*.jpg" -newer "$MARK" 2>/dev/null | sort); rm -f "$MARK"
TOTAL=$(echo "$SHOTS" | grep -c . ); FMT=%02d; [ "$TOTAL" -gt 100 ] && FMT=%03d
n=0; for f in $SHOTS; do cp "$f" "$O/$(printf $FMT $n).jpg"; n=$((n+1)); done
py - "$D/nicjk/qconsole.log" "$O/viewpos.json" "$n" <<'PY'
import sys, re, json
L = re.findall(r"\((-?\d+) (-?\d+) (-?\d+)\) : (-?\d+)", open(sys.argv[1], errors="replace").read())
n = int(sys.argv[3]); L = L[-n:] if n else []
json.dump([{"eye": [int(a), int(b), int(c)], "yaw": int(y)} for a, b, c, y in L], open(sys.argv[2], "w"))
print("view positions recorded:", len(L), "of", n)
PY
echo "$TAG: $n shots in $O"
