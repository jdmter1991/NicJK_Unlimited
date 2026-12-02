"""Blender (headless, read-only): the scene's view transform (AgX) measured on known colours.
  blender -b --factory-startup --disable-autoexec <file.blend> --python audit_agx_probe.py -- <out_dir>
Writes agx_in.npy (scene-linear RGB, rows: grey ramp from -14 to +6 stops around 0.18, then random colours) and
agx_out.png (the same pixels through the scene's display and view settings, 16 bit)."""
import bpy, sys, numpy as np, os
out = sys.argv[sys.argv.index("--") + 1]; os.makedirs(out, exist_ok=True)
sc = bpy.context.scene
print("AGX view", sc.view_settings.view_transform, sc.view_settings.look, sc.view_settings.exposure, sc.view_settings.gamma, sc.display_settings.display_device)
W, H = 2048, 96
rng = np.random.default_rng(1)
px = np.zeros((H, W, 4), np.float32); px[..., 3] = 1
ev = np.linspace(-14, 6, W); px[:8, :, :3] = (0.18 * 2 ** ev)[None, :, None]
lum = 0.18 * 2 ** rng.uniform(-7, 4, (H - 8, W, 1)); hue = rng.dirichlet([0.6, 0.6, 0.6], (H - 8, W))
px[8:, :, :3] = (lum * hue * 3).astype(np.float32)
img = bpy.data.images.new("t", W, H, float_buffer=True, alpha=True); img.colorspace_settings.name = "Linear Rec.709"
img.pixels.foreach_set(px.reshape(-1))
np.save(os.path.join(out, "agx_in.npy"), px)
sc.render.image_settings.file_format = "PNG"; sc.render.image_settings.color_depth = "16"; sc.render.image_settings.color_mode = "RGB"
img.save_render(os.path.join(out, "agx_out.png"), scene=sc)
print("AGX saved")
