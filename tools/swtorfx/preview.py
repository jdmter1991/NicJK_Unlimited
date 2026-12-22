"""Draws an effect of an unpacked package without the game, from what the core (swfx_tool) says is there: a check of the look, not of the engine.

usage: python -m swtorfx.preview <swfx_tool> <package folder> <effect or alias> <out.png> [times=0.1,0.3 stop=1 distance=2 view=side|front|45 zoom=1 center=x,y,z NAME=value]

The view is a flat projection. The pictures of all the times stand side by side over a dark grey floor of 1 m lines (a SWTOR unit is 10 m).
"""

from __future__ import annotations

import json
import os
import re
import subprocess
import sys
from typing import Dict, List, Tuple

import numpy as np
from PIL import Image, ImageDraw

from . import tor, vpath

SIZE = 480
FACTORS = {"GL_ZERO": lambda s, d: 0, "GL_ONE": lambda s, d: 1, "GL_SRC_COLOR": lambda s, d: s[..., :3], "GL_ONE_MINUS_SRC_COLOR": lambda s, d: 1 - s[..., :3],
           "GL_SRC_ALPHA": lambda s, d: s[..., 3:], "GL_ONE_MINUS_SRC_ALPHA": lambda s, d: 1 - s[..., 3:], "GL_DST_COLOR": lambda s, d: d,
           "GL_ONE_MINUS_DST_COLOR": lambda s, d: 1 - d}
CAMERA, FIXED, FLAT = 0, 1, 2


class Package:
    def __init__(self, folder: str):
        self.folder = folder
        self.materials: Dict[str, Tuple[str, str, str]] = {}
        self.images: Dict[str, np.ndarray] = {}
        for n in os.listdir(os.path.join(folder, "shaders")):
            text = open(os.path.join(folder, "shaders", n), encoding="utf-8").read()
            for m in re.finditer(r"swtorfx/m/(\w+)\s*\{.*?map (\S+)\s+blendFunc (\S+) (\S+)", text, re.S):
                self.materials[m[1]] = (m[2], m[3], m[4])
        self.aliases = dict(re.findall(r'(\S+) "([^"]+)"', open(os.path.join(folder, "ext_data", "swtorfx.cfg"), encoding="utf-8").read()))

    def effect(self, name: str) -> str:
        return os.path.join(self.folder, "swtorfx", "%016x.swfx" % tor.key(vpath.fxspec(self.aliases.get(name, name)).path))

    def image(self, name: str) -> np.ndarray:
        if name not in self.images:
            self.images[name] = np.asarray(Image.open(os.path.join(self.folder, *name.split("/"))).convert("RGBA"), np.float32) / 255
        return self.images[name]


def quad(canvas: np.ndarray, p: np.ndarray, uv: np.ndarray, color: np.ndarray, tex: np.ndarray, src: str, dst: str):
    """Four corners (pixels) in order around; two triangles."""
    for tri in ((0, 1, 2), (0, 2, 3)):
        a, b, c = p[list(tri)]
        area = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])
        x0, y0 = np.maximum(np.floor(np.min([a, b, c], 0)), 0).astype(int)
        x1, y1 = np.minimum(np.ceil(np.max([a, b, c], 0)), [canvas.shape[1], canvas.shape[0]]).astype(int)
        if abs(area) < 1e-6 or x0 >= x1 or y0 >= y1:
            continue
        gx, gy = np.meshgrid(np.arange(x0, x1) + 0.5, np.arange(y0, y1) + 0.5)
        w1 = ((gx - a[0]) * (c[1] - a[1]) - (gy - a[1]) * (c[0] - a[0])) / area
        w2 = ((b[0] - a[0]) * (gy - a[1]) - (b[1] - a[1]) * (gx - a[0])) / area
        w0 = 1 - w1 - w2
        inside = (w0 >= 0) & (w1 >= 0) & (w2 > 0)
        if not inside.any():
            continue
        w = np.stack([w0[inside], w1[inside], w2[inside]], 1)
        t, col = w @ uv[list(tri)], w @ color[list(tri)]
        h, wd = tex.shape[:2]
        s = tex[np.clip((t[:, 1] % 1.000001 * h).astype(int), 0, h - 1), np.clip((t[:, 0] % 1.000001 * wd).astype(int), 0, wd - 1)] * col
        part = canvas[y0:y1, x0:x1]
        d = part[inside]
        part[inside] = np.clip(s[:, :3] * FACTORS[src](s, d) + d * FACTORS[dst](s, d), 0, 1)


def view_axes(name: str) -> np.ndarray:
    """rows: right, up, into the picture; from the side the caster looks to the right"""
    v = {"side": [[0, 0, 1], [0, 1, 0], [1, 0, 0]], "front": [[1, 0, 0], [0, 1, 0], [0, 0, -1]], "45": [[0.7071, 0, 0.7071], [0, 1, 0], [0.7071, 0, -0.7071]]}
    return np.array(v[name], np.float32)


def draw(pk: Package, frame: dict, axes: np.ndarray, center: np.ndarray, scale: float) -> Image.Image:
    im = np.full((SIZE, SIZE, 3), 0.1, np.float32)
    at = lambda q: np.stack([SIZE / 2 + ((q - center) @ axes[0]) * scale, SIZE / 2 - ((q - center) @ axes[1]) * scale], -1)
    for k in range(-40, 41):                                # 1 m
        x = int(SIZE / 2 + (k * 0.1 - center @ axes[0]) * scale)
        if 0 <= x < SIZE:
            im[:, x] += 0.03
    floor = int(SIZE / 2 + (center @ axes[1]) * scale)
    if 0 <= floor < SIZE:
        im[floor] += 0.15
    quads = []
    for m, facing, order, across, down, pos, right, up, axis, w, h, roll, pu, pv, col, c0, c1, blend in frame["sprites"]:
        pos, right, up, axis = (np.array(v, np.float32) for v in (pos, right, up, axis))
        if facing == CAMERA:
            right, up = axes[0], axes[1]
        elif facing not in (FIXED, FLAT):
            up, right = axis, np.cross(axes[2], axis)
            if np.linalg.norm(right) < 1e-3:
                continue
            right = right / np.linalg.norm(right)
        c, s = np.cos(roll), np.sin(roll)
        right, up = right * c + up * s, up * c - right * s
        l, b = -w * (0.5 + pu), -h * (0.5 + pv)
        pts = np.stack([pos + right * x + up * y for x, y in ((l, b), (l, b + h), (l + w, b + h), (l + w, b))])
        x, y = c0 % across, c0 // across
        uv = np.array([(x, y + 1), (x, y), (x + 1, y), (x + 1, y + 1)], np.float32) / [across, down]
        quads.append((order, -float(pos @ axes[2]), m, pts, uv, np.tile(np.array(col, np.float32), (4, 1))))
    for m, cell, cells, points in frame["strips"]:
        q = np.array(points, np.float32)
        for i in range(len(q) - 1):
            along = q[i + 1, :3] - q[i, :3]
            side = np.cross(along, axes[2])
            side /= max(np.linalg.norm(side), 1e-6)
            pts = np.stack([q[i, :3] - side * q[i, 3] / 2, q[i + 1, :3] - side * q[i + 1, 3] / 2, q[i + 1, :3] + side * q[i + 1, 3] / 2, q[i, :3] + side * q[i, 3] / 2])
            uv = np.array([(cell / cells, q[i, 4]), (cell / cells, q[i + 1, 4]), ((cell + 1) / cells, q[i + 1, 4]), ((cell + 1) / cells, q[i, 4])], np.float32)
            quads.append((0, -float(q[i, :3] @ axes[2]), m, pts, uv, np.stack([q[i, 5:9], q[i + 1, 5:9], q[i + 1, 5:9], q[i, 5:9]])))
    for m, order, points in frame["ribbons"]:
        q = np.array(points, np.float32)
        for i in range(len(q) - 1):
            pts = np.stack([q[i, :3], q[i + 1, :3], q[i + 1, 3:6], q[i, 3:6]])
            uv = np.array([(q[i, 6], 0), (q[i + 1, 6], 0), (q[i + 1, 6], 1), (q[i, 6], 1)], np.float32)
            quads.append((order, -float(q[i, :3] @ axes[2]), m, pts, uv, np.stack([q[i, 7:11], q[i + 1, 7:11], q[i + 1, 11:], q[i, 11:]])))
    for _, _, m, pts, uv, col in sorted(quads, key=lambda x: x[:2]):
        if m in pk.materials:
            name, src, dst = pk.materials[m]
            quad(im, at(pts), uv, col, pk.image(name), src, dst)
    return Image.fromarray((np.clip(im, 0, 1) * 255).astype(np.uint8))


def main(argv: List[str]) -> int:
    if len(argv) < 4:
        print(__doc__)
        return 2
    tool, folder, name, out = argv[:4]
    opt = dict(a.split("=", 1) for a in argv[4:])
    times = [float(t) for t in opt.pop("times", "0.1,0.3,0.6,1").split(",")]
    axes, zoom = view_axes(opt.pop("view", "side")), float(opt.pop("zoom", "1"))
    center = opt.pop("center", "")
    pk = Package(folder)
    r = subprocess.run([tool, "draw", pk.effect(name), f"files={folder}", "all=2", "step=0.0333333", f"seconds={max(times) + 0.05}",
                        *[f"{k}={v}" for k, v in opt.items()]], capture_output=True)
    if r.returncode:
        print(r.stderr.decode(), file=sys.stderr)
        return 1
    frames = [json.loads(ln) for ln in r.stdout.decode().splitlines()]
    got = [min(frames, key=lambda f: abs(f["t"] - t)) for t in times]
    pts = np.array([s[5] for f in got for s in f["sprites"]] + [p[:3] for f in got for s in f["strips"] for p in s[3]] + [p[k:k + 3] for f in got for s in f["ribbons"] for p in s[2] for k in (0, 3)] or [[0, 0, 0]], np.float32)
    wide = max([max(s[9], s[10]) for f in got for s in f["sprites"]] + [0.1])
    mid = np.array([float(v) for v in center.split(",")], np.float32) if center else (pts.min(0) + pts.max(0)) / 2
    span = max(float(np.ptp(pts @ axes[0])), float(np.ptp(pts @ axes[1]))) + wide
    sheet = Image.new("RGB", (SIZE * len(got), SIZE))
    for i, f in enumerate(got):
        im = draw(pk, f, axes, mid, SIZE / span * zoom)
        ImageDraw.Draw(im).text((6, 4), f"{f['t']:.2f} s   {len(f['sprites'])} sprites, {len(f['strips'])} arcs, {len(f['ribbons'])} ribbons   {span / zoom * 10:.1f} m wide", (255, 255, 255))
        sheet.paste(im, (SIZE * i, 0))
    sheet.save(out)
    print(f"{out}: {name}, {len(frames)} frames")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
