"""Sample a finite saber blade against a posed JA body. No game files are bundled."""
from dataclasses import dataclass

import numpy as np

from . import ja_emitter, ja_skin


def rigid(model, marker):
    part = ja_emitter.tag(model, marker)
    bone = int(part.bones[0, 0])
    if not (0 <= bone < model.bone_count and np.all(part.bones[:, 0] == bone)
            and np.all(part.weights[:, 0] == 1) and not part.weights[:, 1:].any()):
        raise ValueError("Expected a rigid attachment on one bone at " + marker)
    return bone, part.places


def _dot(a, b):
    return np.einsum("...i,...i->...", a, b)


@dataclass
class Blade:
    name: str
    bone: int
    grip: np.ndarray
    emitter: np.ndarray
    length: float
    scale: float

    def segment(self, poses):
        hand = ja_emitter.surface(poses[:, self.bone], self.grip)
        pose = ja_emitter.blade_matrix(hand, self.emitter)
        # Player scale affects the mesh and hilt but not the gameplay reach.
        start = pose[..., 3]
        end = start + (self.length / self.scale) * pose[..., 2]
        return start, end


def blades(player, hilt, mode, scale=1., length=None, offhand=None):
    if mode not in ("single", "dual", "staff") or (offhand is not None and mode != "dual"):
        raise ValueError("Choose one held single, dual or staff configuration")
    if length is None:
        length = 32. if mode == "staff" else 40.
    if not np.isfinite([length, scale]).all() or min(length, scale) <= 0.:
        raise ValueError("Use a positive length and player scale")
    mounts = [("right", "*r_hand", hilt, "*blade1")]
    if mode == "dual":
        mounts.append(("left", "*l_hand", hilt if offhand is None else offhand, "*blade1"))
    elif mode == "staff":
        mounts.append(("rear", "*r_hand", hilt, "*blade2"))
    out = []
    for name, tag, model, bolt in mounts:
        if model.bone_count != 1:
            raise ValueError("Expected a rigid hilt")
        bone, grip = rigid(player, tag)
        _, local = rigid(model, bolt)
        out.append(Blade(name, bone, grip, ja_emitter.surface(np.eye(3, 4), local), length, scale))
    return out


def intersections(vertices, triangles, starts, ends):
    """Return pose index, triangle index and fraction along the segment.

    A broad phase discards triangles outside each axis interval before
    testing either face. A shared edge may produce two triangle records.
    """
    starts, ends = np.asarray(starts, float), np.asarray(ends, float)
    if (starts.shape != (len(vertices), 3) or ends.shape != starts.shape
            or not np.isfinite(starts).all() or not np.isfinite(ends).all()
            or np.any(np.linalg.norm(ends - starts, axis=1) < 1e-8)):
        raise ValueError("Invalid blade segment")
    lower = np.minimum(starts, ends)
    upper = np.maximum(starts, ends)
    valid = np.ones((len(vertices), len(triangles)), bool)
    for k in range(3):
        q = vertices[:, :, k]
        valid &= ~np.all((q < lower[:, k, None])[:, triangles], axis=2)
        valid &= ~np.all((q > upper[:, k, None])[:, triangles], axis=2)
    frames, faces = np.nonzero(valid)
    a, b, c = vertices[frames[:, None], triangles[faces]].transpose(1, 0, 2)
    edge, other = b - a, c - a
    ray = ends[frames] - starts[frames]
    normal = np.cross(ray, other)
    det = _dot(edge, normal)
    scale = np.divide(1., det, out=np.zeros_like(det), where=np.abs(det) > 1e-10)
    r = starts[frames] - a
    cross = np.cross(r, edge)
    u, v, t = scale * _dot(r, normal), scale * _dot(cross, ray), scale * _dot(cross, other)
    hit = (t > 1e-7) & (t < 1.) & (u >= 0.) & (v >= 0.) & (u + v <= 1.)
    return frames[hit], faces[hit], t[hit]


class Body:
    def __init__(self, player, names, lod=0):
        points, triangles, labels = [], [], []
        count = 0
        for name, part, weights in ja_skin.weighted_parts(player, names, lod):
            coords = np.column_stack((part.places, np.ones(len(weights))))
            points.append(weights[:, :, None] * coords[:, None, :])
            triangles.append(part.triangles + count)
            # Label the triangle by its largest total joint contribution.
            strongest = weights[part.triangles].sum(axis=1).argmax(axis=1)
            labels.extend((name, i, names[j]) for i, j in enumerate(strongest))
            count += len(weights)
        if not triangles:
            raise ValueError("Model has no visible body triangles")
        self.labels = labels
        self.triangles = np.vstack(triangles)
        raw = np.concatenate(points)
        self.bones = np.flatnonzero(np.any(raw != 0, axis=(0, 2)))
        self.points = raw[:, self.bones].reshape(count, -1).T.copy()
        self.count = len(names)

    def contacts(self, poses, emitters):
        """Yield one entry per surface crossing in pose order, in game units."""
        if (poses.shape != (len(poses), self.count, 3, 4) or not np.isfinite(poses).all()):
            raise ValueError("Invalid posed skeleton")
        stride = max(1, min(64, 350000 // len(self.triangles)))
        for first in range(0, len(poses), stride):
            block = poses[first:first+stride]
            skin = block[:, self.bones].transpose(0, 2, 1, 3).reshape(len(block) * 3, -1)
            vertices = (skin @ self.points).reshape(len(block), 3, -1).transpose(0, 2, 1)
            rows = []
            for blade in emitters:
                begin, end = blade.segment(block)
                frame, face, frac = intersections(vertices, self.triangles, begin, end)
                for i, j, dist in zip(frame, face, frac):
                    rows.append((first + int(i), blade.name, float(dist * blade.length), *self.labels[j]))
            yield from sorted(rows)
