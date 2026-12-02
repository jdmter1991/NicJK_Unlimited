"""Blender (headless, read-only): the light of the source scene's world (sky) and sun on a white ball in empty space.
  blender -b --factory-startup --disable-autoexec <file.blend> --python audit_sky_probe.py -- <out_dir>
A new scene with the source scene's world and a copy of its sun holds one diffuse ball; it is rendered from above
and from below, once with the sky alone and once with the sun as well. Passes (scene-linear): diffuse direct and
normal -> <out_dir>/probe_<sky|sun>_<top|bottom>.exr. The light that reaches a surface as a function of its
normal comes out of these (tools/bake_gi_inputs.py). The .blend is never saved."""
import bpy, sys, os, math
out = sys.argv[sys.argv.index("--") + 1]; os.makedirs(out, exist_ok=True)
src = bpy.context.scene
sun = [o for o in src.objects if o.type == "LIGHT" and o.data.type == "SUN" and not o.hide_render]
sc = bpy.data.scenes.new("probe"); sc.world = src.world
bpy.context.window.scene = sc
vl = sc.view_layers[0]
me = bpy.data.meshes.new("ball")
import bmesh
bm = bmesh.new(); bmesh.ops.create_uvsphere(bm, u_segments=96, v_segments=48, radius=1.0); bm.to_mesh(me); bm.free()
for p in me.polygons:
    p.use_smooth = True
ball = bpy.data.objects.new("ball", me); sc.collection.objects.link(ball)
mat = bpy.data.materials.new("white"); mat.use_nodes = True
b = mat.node_tree.nodes.get("Principled BSDF")
b.inputs["Base Color"].default_value = (1, 1, 1, 1); b.inputs["Roughness"].default_value = 1.0
try:
    b.inputs["Specular IOR Level"].default_value = 0.0
except Exception:
    pass
me.materials.append(mat)
suns = []
for s in sun:
    c = bpy.data.objects.new("sun_copy", s.data); c.matrix_world = s.matrix_world.copy(); sc.collection.objects.link(c); suns.append(c)
cd = bpy.data.cameras.new("pc"); cam = bpy.data.objects.new("pc", cd); sc.collection.objects.link(cam)
cd.type = "ORTHO"; cd.ortho_scale = 2.0; cd.clip_start = 0.1; cd.clip_end = 100.0; sc.camera = cam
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
    print("PROBE cpu:", e)
sc.cycles.samples = 1024; sc.cycles.use_denoising = False; sc.cycles.max_bounces = 0
sc.render.resolution_x = sc.render.resolution_y = 256; sc.render.resolution_percentage = 100
sc.render.film_transparent = True
vl.use_pass_diffuse_direct = vl.use_pass_normal = True
try:
    sc.render.image_settings.media_type = "MULTI_LAYER_IMAGE"
except Exception as e:
    print("PROBE media_type:", e)
sc.render.image_settings.file_format = "OPEN_EXR_MULTILAYER"; sc.render.image_settings.color_depth = "32"; sc.render.image_settings.exr_codec = "NONE"
# a mirror ball under the sky alone: what light rays (not camera rays) see of the world in every direction
mir = bpy.data.materials.new("mirror"); mir.use_nodes = True
mb = mir.node_tree.nodes.get("Principled BSDF")
mb.inputs["Base Color"].default_value = (1, 1, 1, 1); mb.inputs["Roughness"].default_value = 0.0; mb.inputs["Metallic"].default_value = 1.0
sc.cycles.max_bounces = 2; sc.cycles.samples = 256
sc.render.resolution_x = sc.render.resolution_y = 768
me.materials.clear(); me.materials.append(mir)
for c in suns:
    c.hide_render = True
for nm, loc, rot in (("top", (0, 0, 10), (0, 0, 0)), ("bottom", (0, 0, -10), (math.pi, 0, 0))):
    cam.location = loc; cam.rotation_euler = rot
    sc.render.filepath = os.path.join(out, "probe_mirror_%s.exr" % nm)
    bpy.ops.render.render(write_still=True)
    print("PROBE rendered mirror", nm, flush=True)
me.materials.clear(); me.materials.append(mat)
sc.cycles.max_bounces = 0; sc.cycles.samples = 1024
sc.render.resolution_x = sc.render.resolution_y = 256
for mode in ("sky", "sun"):
    for c in suns:
        c.hide_render = (mode == "sky")
    for nm, loc, rot in (("top", (0, 0, 10), (0, 0, 0)), ("bottom", (0, 0, -10), (math.pi, 0, 0))):
        cam.location = loc; cam.rotation_euler = rot
        sc.render.filepath = os.path.join(out, "probe_%s_%s.exr" % (mode, nm))
        bpy.ops.render.render(write_still=True)
        print("PROBE rendered", mode, nm, flush=True)
print("PROBE done suns", len(suns))
