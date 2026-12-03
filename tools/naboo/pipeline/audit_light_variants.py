"""Blender (headless, read-only): the source scene's lighting without its surface colours, from game cameras.
  blender -b --factory-startup --disable-autoexec <file.blend> --python audit_light.py -- <out_dir> <cams.json>
Same cams.json as render_ref.py. Per camera, Cycles passes read back as scene-linear numbers and saved to
<out_dir>/light_<name>.npz: combined, diffcol (surface colour), diffdir (direct light on diffuse, no colour),
diffind (indirect light: sky and light bounced off the scene's own materials), normal and position (world).
Also prints the scene's view settings, world and sun."""
import bpy, sys, json, math, os
import numpy as np
out_dir, spec = sys.argv[sys.argv.index("--") + 1:][:2]
out_dir = os.path.abspath(out_dir); S = json.load(open(spec)); os.makedirs(out_dir, exist_ok=True)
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
import os as _os
MODE = _os.environ.get("LIGHT_MODE", "")
if "nosun" in MODE:
    for o in sc.objects:
        if o.type == "LIGHT" and o.data.type == "SUN":
            o.data.energy = 0.0; print("LIGHT sun off", o.name)
if "nofog" in MODE:
    for o in sc.objects:
        if o.name.startswith("HeightFog"):
            o.hide_render = True; print("LIGHT fog off", o.name)
if "white" in MODE:
    w2 = bpy.data.worlds.new("white"); w2.use_nodes = True
    bg = [n for n in w2.node_tree.nodes if n.type == "BACKGROUND"][0]
    bg.inputs[0].default_value = (1, 1, 1, 1); bg.inputs[1].default_value = 1.0
    sc.world = w2; print("LIGHT white world")
if "nonormal" in MODE:
    cut = 0
    trees = [m.node_tree for m in bpy.data.materials if m.node_tree] + list(bpy.data.node_groups)
    for t in trees:
        for l in list(t.links):
            if l.to_socket.name in ("Normal", "Coat Normal", "Tangent") and l.to_node.type not in ("GROUP_OUTPUT", "NORMAL_MAP", "BUMP"):
                t.links.remove(l); cut += 1
    print("LIGHT normal links cut", cut)
if "override" in MODE:
    mo = bpy.data.materials.new("plainwhite"); mo.use_nodes = True
    nt = mo.node_tree; nt.nodes.clear()
    d = nt.nodes.new("ShaderNodeBsdfDiffuse"); d.inputs[0].default_value = (0.8, 0.8, 0.8, 1); o_ = nt.nodes.new("ShaderNodeOutputMaterial"); nt.links.new(d.outputs[0], o_.inputs[0])
    vl.material_override = mo; print("LIGHT material override")
if "nofx" in MODE:
    nf = 0
    for o in sc.objects:
        if o.name.startswith("FX_") or o.name.startswith("BD_FogBillboard"):
            o.hide_render = True; nf += 1
    print("LIGHT fx objects hidden", nf)
if "fxonly" in MODE:
    import collections
    cnt = collections.Counter()
    for o in sc.objects:
        if o.name.startswith("FX_"):
            for m in o.modifiers:
                if m.type == "NODES": cnt[(o.name.split(".")[0][:34], m.node_group.name if m.node_group else None, m.show_render)] += 1
    for k, n in cnt.most_common(40): print("LIGHT fx", n, k)
if "noscatter" in MODE:
    for o in sc.objects:
        if o.name in ("Terrain_Near", "Terrain_Far"):
            for m in o.modifiers:
                if m.type == "NODES": m.show_render = False; print("LIGHT scatter off", o.name, m.name, m.node_group.name if m.node_group else None)
if "obindex" in MODE:
    names = {}
    for i, o in enumerate(sc.objects):
        o.pass_index = i + 1; names[i + 1] = o.name
    vl.use_pass_object_index = True
    json.dump(names, open(os.path.join(out_dir, "object_index.json"), "w"))
    print("LIGHT object index pass", len(names))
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
