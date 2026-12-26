"""Check the saber paths in a local JA review against skinned model triangles.

This is a geometry check of the stored poses. It cannot test collision, attack
damage, torso aim or runtime blending. The full stock blade starts at the
emitter. Old reviews with only a hand tag omit the first four grip units.
"""
import argparse
import base64
import csv
import json
from pathlib import Path
import struct
import zlib

import numpy as np

from . import ghoul2, ja, scene

MODELS = ("kyle", "jedi", "luke", "tavion", "desann", "reborn")


def decode(value):
    """Read the scene.blob stored by ja_review in its local material file."""
    content = zlib.decompress(base64.b64decode(value, validate=True))
    size, = struct.unpack_from("<I", content)
    header = json.loads(content[4:4 + size])
    arrays = {}
    keys = ["matrices", "weapon"]
    if "emitter" in header["arrays"]:
        keys.append("emitter")
    for key in keys:
        field = header["arrays"][key]
        if field["type"] != "float32":
            raise ValueError(f"{key} must contain 32-bit floats")
        array = np.frombuffer(content, dtype="<f4", count=int(np.prod(field["shape"])),
                              offset=4 + size + field["at"]).reshape(field["shape"])
        if not np.all(np.isfinite(array)):
            raise ValueError(f"{key} contains non-finite values")
        arrays[key] = array
    return arrays


def skin(base, name):
    root = f"models/players/{name}/"
    model = ghoul2.ModelFile(base.read(root + "model.glm"))
    parts = [p for p in scene.skin_of(model, base.text(root + "model_default.skin"), {})
             if p[1].strip().lower() not in ("*off", "*off*")]
    ranges, arrays = scene._parts(parts)
    surface = np.repeat([p["name"] for p in ranges], [p["count"] // 3 for p in ranges])
    vertices = arrays["places"]
    scaled = arrays["weights"][..., None] * np.column_stack((vertices, np.ones(len(vertices), "f4")))[:, None, :]
    index = arrays["bones"]
    share, slot = np.nonzero(arrays["weights"] > 0)
    active = index[share, slot]
    tags = {}
    for hand in ("l", "r"):
        bolt = next(s.lods[0] for s in model.surfaces if s.name == f"*{hand}_hand")
        tags[hand] = ghoul2.bolt_matrix(bolt, np.repeat(np.eye(3, 4)[None], 53, 0))

    def apply(matrices):
        out = np.zeros((len(matrices), len(vertices), 3), dtype="f4")
        # Each vertex has one entry for a driving bone. Accumulate by
        # influence slot to avoid duplicate-index reduction on shared vertices.
        for k in range(index.shape[1]):
            nz = slot == k
            ix = share[nz]
            if len(ix):
                out[:, ix] += np.einsum("ftij,tj->fti", matrices[:, active[nz]], scaled[ix, k])
        return out
    return apply, arrays["triangles"], surface, tags


def dot(a, b):
    return np.einsum("...i,...i->...", a, b)


def intersect(origin, axis, vertices, triangles, near=4.0, far=40.0):
    """Two-sided ray versus all triangles. Return frame, face and bolt distance."""
    a, b, c = (vertices[:, triangles[:, i]] for i in range(3))
    u, v = b - a, c - a
    normal = np.cross(axis[:, None], v)
    determinant = dot(u, normal)
    ok = np.abs(determinant) > 1e-6
    m = np.divide(1, determinant, out=np.zeros_like(determinant), where=ok)
    offset = origin[:, None] - a
    alpha = dot(offset, normal) * m
    ok &= (alpha >= 0) & (alpha <= 1)
    cross = np.cross(offset, u)
    beta = dot(axis[:, None], cross) * m
    length = dot(v, cross) * m
    hit = ok & (beta >= 0) & (alpha + beta <= 1) & (length >= near) & (length <= far)
    frame, face = np.nonzero(hit)
    return frame, face, length[frame, face]


def hilt_triangles(saber):
    return np.concatenate([p.places[p.triangles] for _, _, _, p in saber.parts])


def pierced(edges, faces):
    """Match batches of triangles and test their three edges, in one direction."""
    p = edges
    direction = np.roll(p, -1, axis=1) - p
    a, b, c = np.split(faces, 3, axis=1)
    u, v, w = b - a, c - a, p - a
    normal = np.cross(direction, v)
    cross = np.cross(w, u)
    dot = lambda x, y: (x * y).sum(-1)
    det = dot(u, normal)
    scale = np.divide(1., det, out=np.zeros_like(det), where=np.abs(det) > 1e-8)
    x, y, d = (dot(w, normal) * scale, dot(direction, cross) * scale, dot(v, cross) * scale)
    return ((x >= 0.) & (y >= 0.) & (x + y <= 1.) & (d > 1e-6) & (d < 1. - 1e-6)).any(axis=1)


def hilt_test(poses, vertices, triangles, surfaces, grip, ids=None):
    """Work in the rigid hilt's frame. Discard separated boxes first."""
    where = (vertices - poses[:, None, :, 3]) @ poses[..., :3]
    low, high = grip.min(1), grip.max(1)
    lo, hi = low.min(0), high.max(0)
    if ids is None:
        ids = np.flatnonzero([not str(s).startswith(("r_hand", "l_hand")) for s in surfaces])
    candidates = where[:, triangles[ids]]
    lower, upper = candidates.min(2), candidates.max(2)
    frames, parts = np.nonzero(((lower <= hi) & (upper >= lo)).all(-1))
    if not len(frames):
        return []
    faces = candidates[frames, parts]
    a, b = np.nonzero(((lower[frames, parts, None] <= high) & (upper[frames, parts, None] >= low)).all(-1))
    if not len(a):
        return []
    mask = pierced(faces[a], grip[b]) | pierced(grip[b], faces[a])
    return sorted({(int(frames[i]), str(surfaces[ids[parts[i]]])) for i in a[mask]})


def geometry(clip, model, grip=None):
    # The material file includes the exact same lifted poses as the browser.
    apply, triangles, surfaces, _ = model
    matrices = clip["matrices"]
    blade = clip.get("emitter", clip["weapon"])
    near = 0. if "emitter" in clip else 4.
    if matrices.shape[1:] != (53, 3, 4) or blade.shape != (len(matrices), 3, 4):
        raise ValueError("Unexpected JA review dimensions")
    hits, touches = [], []
    ids = None
    if grip is not None:
        if "emitter" not in clip:
            raise ValueError("A matched emitter is required to test the grip")
        ids = np.flatnonzero([not str(s).startswith(("r_hand", "l_hand")) for s in surfaces])
    min_axis = float(np.min(np.linalg.norm(blade[:, :, 2], axis=-1)))
    for start in range(0, len(matrices), 20):
        span = slice(start, start + 20)
        vertices = apply(matrices[span])
        ix, iy, distance = intersect(blade[span, :, 3], blade[span, :, 2], vertices, triangles, near=near)
        if grip is not None:
            poses = clip["weapon"][span]
            touches.extend((start + i, region) for i, region in
                           hilt_test(poses, vertices, triangles, surfaces, grip, ids))
        hits.extend((start + int(i), str(surfaces[j]), round(float(d), 3)) for i, j, d in zip(ix, iy, distance))
    hilt = {}
    if grip is not None:
        hilt = dict(hilt_samples=len({i for i, _ in touches}),
                    hilt_surfaces=" ".join(sorted({s for _, s in touches})),
                    hilt_crossings=json.dumps(touches, separators=(",", ":")))
    return dict(samples=len(matrices), min_axis=round(min_axis, 6), hits=len(hits), **hilt,
                hit_samples=len({i for i, _, _ in hits}),
                min_distance=min((d for _, _, d in hits), default=None),
                max_distance=max((d for _, _, d in hits), default=None),
                surfaces=" ".join(sorted({name for _, name, _ in hits})),
                intersections=json.dumps(hits, separators=(",", ":")))


def report(base, catalog, clips, names):
    grip = None
    if catalog.get("saber"):
        from .ja_emitter import Single
        saber = Single(base, base.humanoid())
        if saber.info != catalog["saber"]:
            raise ValueError("Use the matching hilt and player model")
        grip = hilt_triangles(saber)
    models = {n: skin(base, n) for n in names}
    for model in models.values():
        for hand, tag in model[3].items():
            if not np.allclose(tag, models["kyle"][3][hand], atol=1e-4):
                raise ValueError("The grip requires model-specific analysis")
    for slot in catalog["slots"]:
        key = slot["id"]
        options = [("stock", "ja/" + key), ("previous", slot["current"]["library"] + "/" + key)]
        options += [(v["role"], v["id"]) for v in slot["candidates"]]
        for kind, asset in options:
            clip = decode(clips[asset])
            for name, model in models.items():
                yield dict(slot=key, role=kind, id=asset, model=name, **geometry(clip, model, grip))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("base", type=Path)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--models", nargs="+", default=MODELS, choices=MODELS)
    args = parser.parse_args()
    base = ja.JaBase(str(args.base))
    try:
        folder = args.folder
        catalog = json.loads((folder / "catalog.json").read_text(encoding="utf-8-sig"))
        clips = json.loads((folder / "material.json").read_text(encoding="utf-8-sig"))["clips"]
        with (folder / "mesh.csv").open("w", newline="", encoding="utf-8-sig") as file:
            table = None
            rows = 0
            for record in report(base, catalog, clips, list(dict.fromkeys(["kyle"] + list(args.models)))):
                if table is None:
                    table = csv.DictWriter(file, fieldnames=record.keys())
                    table.writeheader()
                table.writerow(record)
                rows += 1
        print(f"{rows} motion and mesh combinations tested")
    finally:
        base.close()


if __name__ == "__main__":
    main()
