#!/bin/bash
# Compiles a map exported by export_duracrete_map.py with Duracrete, the stages and switches of its compile.bat.
#   duracrete_compile.sh <mapname> [bsp] [vis] [light]      (default: all three; light = the "quick" setting)
# The map lies in devgame_naboo/nicjk/maps; logs go to naboo/export/duracrete/<mapname>_<stage>.log with timings.
R="/e/jedi academy modding archive/TaystJK_AI_Claude_Code_improvements"; cd "$R" || exit 1
D=external_tools/duracrete_src/bin/duracrete.exe
GD="E:\jedi academy modding archive\Jedi Academy TaystJK_AI test\GameData"
HP="$(cygpath -w "$R/devgame_naboo")"; MAP="$(cygpath -w "$R/devgame_naboo/nicjk/maps/$1.map")"
O=naboo/export/duracrete; mkdir -p $O; N=$1; shift; ST="${*:-bsp vis light}"
COMMON=(-lowpriority -game ja -fs_basepath "$GD" -fs_homepath "$HP" -fs_game nicjk)
for s in $ST; do
  t0=$(date +%s)
  case $s in
    bsp) rm -f devgame_naboo/nicjk/maps/$N.lin; $D "${COMMON[@]}" -meta -patchmeta -patchbothsides "$MAP" > $O/${N}_bsp.log 2>&1;;
    vis) $D "${COMMON[@]}" -vis -saveprt -fast "$MAP" > $O/${N}_vis.log 2>&1;;
    light) $D "${COMMON[@]}" -light -fast -filter -patchshadows -vertexnudge solid "$MAP" > $O/${N}_light.log 2>&1;;
  esac
  echo "$s: exit $? in $(( $(date +%s) - t0 )) s; $(grep -a -c 'ERROR\|leaked' $O/${N}_$s.log) error lines; bsp $(stat -c %s devgame_naboo/nicjk/maps/$N.bsp 2>/dev/null) bytes"
done
