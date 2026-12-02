#!/bin/bash
# Rebuild of the drawn world only (ground textures, materials): no collision, routes or spawns.
# (rebuild_world_chain.sh without its collision steps)
# cook -> textures -> vertex AO -> sky occlusion -> glow lights -> lamp occlusion. Log naboo/rebuild_<tag>.log
TAG=${1:-world}
R="/e/jedi academy modding archive/TaystJK_AI_Claude_Code_improvements"; cd "$R/naboo" || exit 1
G="../devgame_naboo/nicjk"; L="rebuild_$TAG.log"; : > "$L"
step() { echo "== $(date +%H:%M:%S) $*" | tee -a "$L"; }
step cook
py tools/cook_v1.py export/city naboo_theed $G > export/city/cook_$TAG.log 2>&1 || { tail -5 export/city/cook_$TAG.log | tee -a "$L"; exit 1; }
grep -o '"gap_fill": {[^}]*}' export/city/cook_$TAG.log | head -2 | cut -c1-300 | tee -a "$L"
step dds; py tools/convert_textures_dds.py $G 2>&1 | tail -1 | cut -c1-100 | tee -a "$L"
step vertex_ao; build_tools/bake_vertex_ao.exe $G/maps/naboo_theed.tworld $G/maps/naboo_theed.tao 96 24 | cut -c1-90 | tee -a "$L"
step sky_occlusion; py tools/bake_sky_occlusion.py export/city $G naboo_theed city 2>&1 | tail -1 | cut -c1-200 | tee -a "$L"
step glow_lights; py tools/glow_lights.py $G naboo_theed 2>&1 | tail -1 | tee -a "$L"
step lamp_occlusion; py tools/bake_lamp_occlusion.py $G naboo_theed export/city 2>&1 | tail -1 | tee -a "$L"
# sky and bounce light of the source scene per vertex and placement (needs export/audit/sky_probe.json from
# tools/audit_sky_probe.py, once per source scene)
step source_light; py tools/bake_gi_inputs.py $G naboo_theed export/audit/sky_probe.json export/city/gi_inputs.txt | cut -c1-200 | tee -a "$L"
build_tools/bake_vertex_gi.exe $G/maps/naboo_theed.tworld export/city/gi_inputs.txt $G/maps/naboo_theed.tgi 64 $G/maps/naboo_theed.tsky 2>&1 | tail -2 | cut -c1-300 | tee -a "$L"
step done
