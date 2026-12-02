"""Blender (headless, read-only): the source scene's lighting without its surface colours, from game cameras.
  blender -b --factory-startup --disable-autoexec <file.blend> --python audit_light.py -- <out_dir> <cams.json>
Same cams.json as render_ref.py. Per camera, Cycles passes read back as scene-linear numbers and saved to
<out_dir>/light_<name>.npz: combined, diffcol (surface colour), diffdir (direct light on diffuse, no colour),
diffind (indirect light: sky and light bounced off the scene's own materials), normal and position (world).
Also prints the scene's view settings, world and sun."""
import bpy, sys, json, math, os
import numpy as np
out_dir, spec = sys.argv[sys.argv.index("--") + 1:][:2]
S = json.load(open(spec)); os.makedirs(out_dir, exist_ok=True)
sc = bpy.context.scene; vl = bpy.context.view_layer
vs = sc.view_settings
print("LIGHT view_transform", vs.view_transform, "look", vs.look, "exposure", vs.exposure, "gamma", vs.gamma, "display", sc.display_settings.display_device)
for o in sc.objects:
    if o.type == "LIGHT" and o.data.type == "SUN":
        d = o.matrix_world.to_3x3() @ __import__("mathutils").Vector((0, 0, -1))
        print("LIGHT sun", o.name, "color", tuple(round(c, 4) for c in o.data.color), "strength", o.data.energy, "angle", round(math.degrees(o.data.angle), 2), "dir", tuple(round(x, 4) for x in d), "hide_render", o.hide_render)
w = sc.world
if w and w.node_tree:
    for n in w.node_tree.nodes:
        extra = ""
        if n.type == "BACKGROUND":
            extra = "color %s strength %s linked %s" % (tuple(round(c, 4) for c in n.inputs[0].default_value), n.inputs[1].default_value, n.inputs[0].is_linked)
        if n.type == "TEX_ENVIRONMENT" and n.image:
            extra = n.image.name + " %dx%d" % tuple(n.image.size)
        print("LIGHT world node", n.type, n.name, extra)
sc.render.engine = "CYCLES"
try:
    prefs = bpy.context.preferences.addons["cycles"].preferences
    for kind in ("OPTIX", "CUDA"):
        prefs.compute_device_type = kind; prefs.get_devices()
        if [d for d in prefs.devices if d.type == kind]:
            for d in prefs.devices:
                d.use = d.type == kind
            sc.cycles.device = "GPU"; break
except Exception as e:
    print("LIGHT cpu:", e)
sc.cycles.samples = int(S.get("light_samples", 96)); sc.cycles.use_denoising = False; sc.cycles.max_bounces = 4
W, H = 480, 270
sc.render.resolution_x, sc.render.resolution_y = W, H; sc.render.resolution_percentage = 100
sc.render.use_persistent_data = True
vl.use_pass_diffuse_color = vl.use_pass_diffuse_direct = vl.use_pass_diffuse_indirect = vl.use_pass_normal = True
vl.use_pass_position = True
try:
    sc.render.image_settings.media_type = "MULTI_LAYER_IMAGE"
except Exception as e:
    print("LIGHT media_type:", e)
sc.render.image_settings.file_format = "OPEN_EXR_MULTILAYER"; sc.render.image_settings.color_depth = "32"; sc.render.image_settings.exr_codec = "NONE"
sc.frame_set(int(S.get("frame", 24)))
cd = bpy.data.cameras.new("lc"); cam = bpy.data.objects.new("lc", cd); sc.collection.objects.link(cam)
cd.sensor_fit = "HORIZONTAL"; cd.angle = math.radians(float(S.get("hfov", 96.4))); cd.clip_start = 0.1; cd.clip_end = 40000.0
sc.camera = cam; UPM = S["units_per_metre"]; ORG = S["origin_m"]
for c in S["cams"]:
    cam.location = [c["pos"][i] / UPM + ORG[i] for i in range(3)]
    cam.rotation_euler = (math.radians(90.0 - c.get("pitch_down", 0.0)), 0.0, math.radians(c["yaw"] - 90.0))
    p = os.path.join(out_dir, "light_" + c["name"] + ".exr"); sc.render.filepath = p
    bpy.ops.render.render(write_still=True)
    print("LIGHT rendered", c["name"], flush=True)
print("LIGHT done")
