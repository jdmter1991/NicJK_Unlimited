"""Sample the stock MP single_1 emitter on the actual right hand attachment.

The exported review uses one display-only transform for the hilt mesh. This
never adds a bone to an animation, changes a hit volume or alters grip fitting.
"""
import hashlib
import re

import numpy as np

from . import ghoul2, scene

SABER = "ext_data/sabers/single_1.sab"
BODY = "models/players/kyle/model.glm"
LENGTH = 40.


def tag(model, name):
    parts = [s.lods[0] for s in model.surfaces if s.name == name and s.lods and s.flags & ghoul2.BOLT]
    if len(parts) != 1 or parts[0].places.shape != (3, 3):
        raise ValueError(f"{name} must be a single triangle")
    return parts[0]


def unit(vectors):
    size = np.linalg.norm(vectors, axis=-1, keepdims=True)
    if not np.all(np.isfinite(size)) or np.any(size < 1e-8):
        raise ValueError("Degenerate attachment")
    return vectors / size


def surface(matrices, points):
    """G2_ProcessSurfaceBolt2 on a triangle attached to a single bone.

    The engine orthogonalizes the posed edges. With a linear interpolation
    between keys this is different from transforming a precomputed frame.
    """
    points = np.asarray(points, dtype=float)
    if points.shape != (3, 3):
        raise ValueError("Expected three local-space vertices")
    vertices = matrices[..., :3] @ points.T + matrices[..., 3:4]
    short = vertices[..., 0] - vertices[..., 2]
    long = vertices[..., 1] - vertices[..., 0]
    x = unit(short)
    y = unit(long - (long * x).sum(axis=-1, keepdims=True) * x)
    return np.stack((x, y, unit(np.cross(x, y)), vertices[..., 2]), axis=-1)


def blade_matrix(attachment, emitter):
    """Keep the shaft origin at *blade1 and orient column 2 as the MP trace.

    G2API_GetBoltMatrix exchanges the first two axes for MP. NEGATIVE_Y
    is therefore negative local X of the pre-exchange *blade1 surface.
    """
    raw = ghoul2.multiply(attachment, emitter[None])
    return np.stack((raw[..., 1], -raw[..., 2], -raw[..., 0], raw[..., 3]), axis=-1)


class Single:
    def __init__(self, base, skeleton):
        cfg = base.read(SABER)
        text = cfg.decode("latin1")
        name = re.search(r'(?im)^\s*saberModel\s+"?([^"\s]+)', text)
        length = re.search(r'(?im)^\s*saberLength\s+([0-9.]+)', text)
        if not name or not length or float(length[1]) != LENGTH:
            raise ValueError("Expected the stock 40-unit single_1")
        path = name[1].lower()
        mesh, body = base.read(path), base.read(BODY)
        hilt = ghoul2.ModelFile(mesh)
        grip = tag(ghoul2.ModelFile(body), "*r_hand")
        tip = tag(hilt, "*blade1")
        self.bone = skeleton.number["rhang_tag_bone"]
        if hilt.bone_count != 1 or hilt.skeleton != "*default":
            raise ValueError("Expected the stock rigid hilt")
        for tri, bone in ((grip, self.bone), (tip, 0)):
            if np.any(tri.bones[:, 0] != bone) or not np.all(tri.weights[:, 0] == 1):
                raise ValueError("Expected rigid attachment vertices")
        self.points = grip.places
        self.local = surface(np.eye(3, 4), tip.places)
        self.parts = []
        # The extra transform is uploaded to the browser only. These points
        # are local to the grip, so the frame's translation supplies the lift.
        for s in hilt.surfaces:
            if s.flags & ghoul2.BOLT or not s.lods or not len(s.lods[0].triangles):
                continue
            p = s.lods[0]
            bones = np.full_like(p.bones, len(skeleton.names))
            part = ghoul2.Part(p.places, p.normals, p.uvs, bones, p.weights, p.triangles)
            self.parts.append((s.name, s.shader, False, part))
        if not self.parts:
            raise ValueError("Missing hilt surfaces")
        self.info = dict(name="single_1", model=path, grip="*r_hand", tag="*blade1", length=LENGTH,
                         offset=self.local[:, 3].tolist(), axis=(-self.local[:, 0]).tolist(),
                         files={k: hashlib.sha256(v).hexdigest() for k, v in
                                ((SABER, cfg), (path, mesh), (BODY, body))})

    def pose(self, matrices):
        hand = surface(matrices[:, self.bone], self.points)
        return scene._lift(hand), scene._lift(blade_matrix(hand, self.local))
