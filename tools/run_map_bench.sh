#!/bin/sh
# Client benchmark on any map with 31 bots + the local player at 1920x1080, from devgame_naboo, for A/B tests of
# renderer DLLs. Frame times come from com_speeds ("all:" ms per frame) between BENCH markers.
#   run_map_bench.sh <map> <label> <renderer dll in devgame_naboo>
#   POS="x y z yaw|x y z yaw|..."  fixed camera positions; empty = spin in place at the spectator start
#   BENCH_CMDS="..."                console commands when the bots are in
# The DLL is copied over rd-vulkant_x86_64.dll for the run; the original is put back afterwards.
R="/e/jedi academy modding archive/TaystJK_AI_Claude_Code_improvements"
D="$R/devgame_naboo"; OUT="$R/reports/map_bench"
GD="E:\\jedi academy modding archive\\Jedi Academy TaystJK_AI test\\GameData"
MAP=$1; L=$2; DLL=$3
mkdir -p "$OUT"
busy=$(powershell -NoProfile -Command "(Get-Process | Where-Object { \$_.Name -like 'nicjk*' -or \$_.Name -eq 'blender' } | Measure-Object).Count" 2>/dev/null | tr -d '\r\n ')
if [ "$busy" != "0" ]; then echo "BUSY: $busy game or Blender process(es) running; not starting"; exit 3; fi
cd "$D" || exit 1
cp -n rd-vulkant_x86_64.dll rd-vulkant_x86_64.dll.mapbench_orig
cp "$DLL" rd-vulkant_x86_64.dll || exit 1
powershell -NoProfile -Command ". '$(cygpath -w "$R/tools/bot_names.ps1")'; Get-BotLines -Bots 31" | tr -d '\r' > nicjk/mapbench_bots.cfg
py - "$D/nicjk/mapbench.cfg" <<'EOF'
import sys, os
EXTRA = os.environ.get("BENCH_CMDS", "").strip().rstrip(";")
EXTRA = (EXTRA + "; ") if EXTRA else ""
P = [p.split() for p in os.environ.get("POS", "").split("|") if p.strip()]
L = []
if P:
    for c in (1, 2):
        for i, (x, y, z, yaw) in enumerate(P):
            nxt = "vstr c%d_p%d" % (c, i + 1) if i + 1 < len(P) else ("vstr c2_p0" if c == 1 else "echo BENCH_END; wait 20; quit")
            L.append('set c%d_p%d "setviewpos %s %s %s %s; wait 150; echo BENCH_BEGIN pass%d_pos%d; wait 1500; echo BENCH_STOP pass%d_pos%d; %s"' % (c, i, x, y, z, yaw, c, i, c, i, nxt))
    first = "vstr c1_p0"
else:
    # spin: turn in place, three times (cl_yawspeed 60: one turn in 6 s)
    for c in (1, 2, 3):
        nxt = "vstr s%d" % (c + 1) if c < 3 else "echo BENCH_END; wait 20; quit"
        L.append('set s%d "echo BENCH_BEGIN pass%d_spin; +right; wait 7200; -right; echo BENCH_STOP pass%d_spin; wait 50; %s"' % (c, c, c, nxt))
    first = "set cl_yawspeed 60; vstr s1"
if os.environ.get("NOBENCH"): first = ""   # BENCH_CMDS runs its own sequence (screenshots) instead
L.append('set benchgo "com_maxfps 125; wait 3500; team s; wait 400; cg_draw2D 1; cg_drawFPS 1; ' + EXTRA + 'echo BENCH_BOTS_READY; set com_maxfps 0; com_speeds 1; ' + first + '"')
L.append("vstr benchgo")
open(sys.argv[1], "w").write("\n".join(L) + "\n")
EOF
rm -f nicjk/qconsole.log
timeout 1200 ./nicjk.x86_64.exe +set fs_basepath "$GD" +set fs_homepath "$(cygpath -w "$D")" +set fs_game nicjk +set cl_renderer rd-vulkant \
  +set r_mode -1 +set r_fullscreen 0 +set r_customwidth 1920 +set r_customheight 1080 +set r_swapInterval 0 \
  +set model NikolayAngelovPrequel/default_hot +set color1 4 +set color2 4 \
  +set sv_maxclients 32 +set g_gametype 0 +set bot_minplayers 0 +set g_inactivity 0 +set fraglimit 0 +set timelimit 0 \
  +set net_port 29181 +set logfile 2 +devmap "$MAP" +exec mapbench_bots.cfg +exec mapbench.cfg > "mapbench_$L.out" 2>&1
echo "exit=$?"
cp rd-vulkant_x86_64.dll.mapbench_orig rd-vulkant_x86_64.dll && rm -f rd-vulkant_x86_64.dll.mapbench_orig
cp nicjk/qconsole.log "$OUT/$L.qconsole.log"
py - "$OUT/$L.qconsole.log" "$L" <<'EOF'
import sys, re
import datetime
def ts(l):
    try: return datetime.datetime.strptime(l[:19], "%Y-%m-%d %H:%M:%S")
    except Exception: return None
sec = None; res = {}; errs = []; t0 = {}; dur = {}
for l in open(sys.argv[1], errors="replace"):
    m = re.search(r"BENCH_BEGIN (\S+)", l)
    if m: sec = m.group(1); res[sec] = []; t0[sec] = ts(l); continue
    if "BENCH_STOP" in l:
        if sec and t0.get(sec) and ts(l): dur[sec] = (ts(l) - t0[sec]).total_seconds()
        sec = None; continue
    m = re.search(r"frame:\d+ all:\s*(\d+)", l)
    if m and sec: res[sec].append(int(m.group(1)))
    if "ERROR" in l or "Exception" in l: errs.append(l[20:140].strip())
tot = []
for k, v in res.items():
    if v:
        s = sorted(v); tot += v
        print("%s %-12s frames %5d  in %3.0f s = %5.1f fps  com_speeds avg %.2f ms  p99 %d ms" % (sys.argv[2], k, len(v), dur.get(k, 0), len(v) / max(dur.get(k, 1), 1), sum(v) / len(v), s[int(len(s) * 0.99) - 1]))
if tot: print("%s ALL avg %.2f ms (%.0f fps), %d frames" % (sys.argv[2], sum(tot) / len(tot), 1000.0 * len(tot) / sum(tot), len(tot)))
print("bots entered:", sum(1 for l in open(sys.argv[1], errors="replace") if "entered the game" in l), " errors:", errs[:3])
EOF
exit 0
