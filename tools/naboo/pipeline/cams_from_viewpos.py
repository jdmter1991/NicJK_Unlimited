"""Reference cameras for Blender from where the game's camera really was.
  py cams_from_viewpos.py <shots_dir>/viewpos.json <template_cams.json> <out_cams.json> [light_samples]
viewpos.json: eye position and yaw per screenshot (tools/audit_shots.sh). template: any Blender camera list of the
audit (units, origin, field of view are taken from it). Names are v000, v001 ... in shot order."""
import sys, json
V = json.load(open(sys.argv[1])); T = json.load(open(sys.argv[2]))
T["cams"] = [{"name": "v%03d" % i, "pos": v["eye"], "yaw": v["yaw"] if v["yaw"] <= 180 else v["yaw"] - 360, "pitch_down": 0.0} for i, v in enumerate(V)]
if len(sys.argv) > 4: T["light_samples"] = int(sys.argv[4])
json.dump(T, open(sys.argv[3], "w")); print("cameras", len(V))
