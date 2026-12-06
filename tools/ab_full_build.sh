#!/bin/sh
# A/B benchmark of complete builds (engine exe, dedicated server, cgame, game, ui, renderer) on devgame_naboo.
#   ab_full_build.sh <label> <build RelWithDebInfo folder> <map> [BENCH_CMDS via env, POS via env, NOBENCH via env]
# The folder's current binaries are saved once to devgame_naboo/ab_full_orig/ and put back after every run, so the
# folder is left as it was found. Frame times / GPU lines come from tools/run_map_bench.sh (31 bots + the player, 1080p).
R="/e/jedi academy modding archive/TaystJK_AI_Claude_Code_improvements"
D="$R/devgame_naboo"
L=$1; B=$2; MAP=$3
FILES="nicjk.x86_64.exe nicjkded.x86_64.exe rd-vulkant_x86_64.dll nicjk/cgamex86_64.dll nicjk/jampgamex86_64.dll nicjk/uix86_64.dll"
mkdir -p "$D/ab_full_orig/nicjk"
for f in $FILES; do [ -f "$D/ab_full_orig/$f" ] || cp "$D/$f" "$D/ab_full_orig/$f"; done
cp "$B/nicjk.x86_64.exe" "$B/nicjkded.x86_64.exe" "$D/" || exit 1
cp "$B/cgamex86_64.dll" "$B/jampgamex86_64.dll" "$B/uix86_64.dll" "$D/nicjk/" || exit 1
cp "$B/rd-vulkant_x86_64.dll" "$D/rd_abfull_$L.dll" || exit 1
sh "$R/tools/run_map_bench.sh" "$MAP" "$L" "rd_abfull_$L.dll"
rc=$?
for f in $FILES; do cp "$D/ab_full_orig/$f" "$D/$f"; done
rm -f "$D/rd_abfull_$L.dll"
exit $rc
