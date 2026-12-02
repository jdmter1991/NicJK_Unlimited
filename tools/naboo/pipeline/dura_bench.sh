#!/bin/bash
# Frame rate of a map from fixed spectator cameras, measured the same way for any map: 3000 frames per camera
# with the frame cap off, timed by the console log's timestamps (whole seconds, so about 3 % at 100 fps).
#   dura_bench.sh <map> <cams.json> <label>        cams.json: [{"pos": [x, y, z], "yaw": deg}, ...]
# No bots: a compiled-BSP version of a map has no collision for them to walk on.
# Output: naboo/export/duracrete/bench_<label>.json and the console log beside it.
MAPN=$1; CAMS=$(realpath "$2"); L=$3
R="/e/jedi academy modding archive/TaystJK_AI_Claude_Code_improvements"; D="$R/devgame_naboo"; O="$R/naboo/export/duracrete"; mkdir -p "$O"
py - "$CAMS" "$D/nicjk/dura_bench.cfg" <<'PY'
import json, sys
C = json.load(open(sys.argv[1])); L = []
for i, c in enumerate(C):
    x, y, z = c["pos"]; nxt = "vstr b%d" % (i + 1) if i + 1 < len(C) else "wait 50; quit"
    L.append('set b%d "setviewpos %d %d %d %d; wait 300; echo BENCH_BEGIN %d; wait 3000; echo BENCH_STOP %d; %s"' % (i, x, y, z, c.get("yaw", 90), i, i, nxt))
L.append('set go "com_maxfps 125; wait 1500; team s; wait 600; noclip; cg_draw2D 0; wait 200; com_maxfps 0; vstr b0"')
L.append("vstr go")
open(sys.argv[2], "w").write("\n".join(L) + "\n")
PY
cd "$D" || exit 1
rm -f nicjk/qconsole.log
t0=$(date +%s)
timeout 1500 ./nicjk.x86_64.exe +set fs_basepath "E:\jedi academy modding archive\Jedi Academy TaystJK_AI test\GameData" +set fs_homepath "$(cygpath -w "$D")" +set fs_game nicjk \
  +set cl_renderer rd-vulkant +set r_mode -1 +set r_fullscreen 0 +set r_customwidth 1920 +set r_customheight 1080 +set r_swapInterval 0 +set net_port 29181 +set logfile 2 \
  +devmap "$MAPN" +exec dura_bench.cfg > /dev/null 2>&1
cp nicjk/qconsole.log "$O/bench_$L.qconsole.log"
py - "$O/bench_$L.qconsole.log" "$O/bench_$L.json" "$L" $(( $(date +%s) - t0 )) <<'PY'
import sys, re, json, datetime
log = open(sys.argv[1], errors="replace").read().splitlines()
ts = lambda l: datetime.datetime.strptime(l[:19], "%Y-%m-%d %H:%M:%S")
beg = {}; fps = {}
for l in log:
    m = re.search(r"BENCH_(BEGIN|STOP) (\d+)", l)
    if not m or "set b" in l:
        continue
    k = int(m.group(2))
    if m.group(1) == "BEGIN":
        beg[k] = ts(l)
    elif k in beg:
        fps[k] = round(3000.0 / max((ts(l) - beg[k]).total_seconds(), 0.5), 1)
first = next((ts(l) for l in log if re.match(r"\d{4}-\d\d-\d\d ", l)), None)
loaded = next((ts(l) for l in log if "entered the game" in l or "BENCH_BEGIN 0" in l), None)
out = {"label": sys.argv[3], "fps_per_camera": fps, "mean_fps": round(sum(fps.values()) / max(len(fps), 1), 1),
       "mean_frame_ms": round(1000.0 * sum(1.0 / v for v in fps.values()) / max(len(fps), 1), 2) if fps else None,
       "run_seconds": int(sys.argv[4])}
json.dump(out, open(sys.argv[2], "w"), indent=1); print(json.dumps(out))
PY
