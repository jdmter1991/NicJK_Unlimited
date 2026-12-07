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
# five normal maps the source reads as sRGB, and the boardwalk fence cut-out, stored as the source uses them
py tools/normal_maps_as_source_reads.py $G export/city | cut -c1-200 | tee -a "$L"
step dds; py tools/convert_textures_dds.py $G 2>&1 | tail -1 | cut -c1-100 | tee -a "$L"
step vertex_ao; build_tools/bake_vertex_ao.exe $G/maps/naboo_theed.tworld $G/maps/naboo_theed.tao 96 24 | cut -c1-90 | tee -a "$L"
step sky_occlusion; py tools/bake_sky_occlusion.py export/city $G naboo_theed city 2>&1 | tail -1 | cut -c1-200 | tee -a "$L"
step glow_lights; py tools/glow_lights.py $G naboo_theed 2>&1 | tail -1 | tee -a "$L"
# sun shadows: the main map and the finer one over the centre (build_tools/shadow_raster.exe, about a minute); the
# lamp bake below reads the sun-only copy and appends its rows
# leaves that let light through (flag 16 in the .tpbr the cook wrote)
py tools/set_leaf_translucency.py $G naboo_theed | tee -a "$L"
# the backdrop trees and bushes as fixed cards for the two bakes (the game turns them towards the camera)
py tools/billboard_cards.py $G naboo_theed export/city export/city/gi_inputs.txt.cards | tee -a "$L"
step sun_shadow; py tools/bake_sun_shadow.py $G naboo_theed --cards export/city/gi_inputs.txt.cards 2>&1 | grep "placements used\|covered" | cut -c1-200 | tee -a "$L"
cp $G/maps/naboo_theed_shadow.dds $G/maps/naboo_theed_shadow_sun.dds
py tools/bake_sun_shadow.py $G naboo_theed --detail --cards export/city/gi_inputs.txt.cards 2>&1 | grep "placements used\|edge over" | cut -c1-200 | tee -a "$L"
step lamp_occlusion; py tools/bake_lamp_occlusion.py $G naboo_theed export/city 2>&1 | tail -1 | tee -a "$L"
# sky and bounce light of the source scene per vertex and placement (needs export/audit/sky_probe.json from
# tools/audit_sky_probe.py, once per source scene)
py tools/write_tfog.py tools/naboo_config.json $G naboo_theed | tee -a "$L"
step source_light; py tools/bake_gi_inputs.py $G naboo_theed export/audit/sky_probe.json export/city/gi_inputs.txt | cut -c1-200 | tee -a "$L"
# about 3.5 hours (progress per pass in export/city/gi_bake_<tag>.log). The parts are kept (GI_RAW_OUT): with GI_RAW_IN=export/city/gi/parts.raw the factors on the
# bounces (tools/fit_gi_gains.py) can be changed in seconds. The renderer reads the packed form (tools/pack_gix.py).
mkdir -p export/city/gi
GI_RAW_OUT=export/city/gi/parts.raw build_tools/bake_vertex_gi.exe $G/maps/naboo_theed.tworld export/city/gi_inputs.txt export/city/gi/naboo_theed.tgi 64 $G/maps/naboo_theed.tsky > export/city/gi_bake_$TAG.log 2>&1 || { tail -3 export/city/gi_bake_$TAG.log | tee -a "$L"; exit 1; }
tail -2 export/city/gi_bake_$TAG.log | cut -c1-300 | tee -a "$L"
cp export/city/gi/naboo_theed.tgi $G/maps/naboo_theed.tgi
py tools/pack_gix.py export/city/gi/naboo_theed.tgix $G/maps naboo_theed 2>&1 | tail -1 | tee -a "$L"
step done
