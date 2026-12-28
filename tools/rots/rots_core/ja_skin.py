"""Measure how weighted JA mesh edges change length through a motion."""
from dataclasses import dataclass

import numpy as np

from . import ghoul2

# Group each roll helper with its parent to identify the joint region.
# Keep the separate weights when predicting what will happen on the mesh.
JOINTS = {
    "elbow": ("humerus", "humerusX", "radius", "radiusX"),
    "wrist": ("radius", "radiusX", "hand"),
    "knee": ("femurYZ", "femurX", "tibia"),
    "ankle": ("tibia", "talus"),
}


@dataclass
class Edges:
    ids: np.ndarray
    packed: np.ndarray
    labels: list

    def ratios(self, posed):
        """One relative length per frame and edge, using rendered LBS weights."""
        if posed.ndim != 4 or posed.shape[-2:] != (3, 4) or not len(posed):
            raise ValueError("Expected one or more poses")
        transforms = posed[:, self.ids].transpose(0, 2, 1, 3).reshape(len(posed) * 3, -1)
        vectors = (transforms @ self.packed).reshape(len(posed), 3, -1)
        lengths = np.sqrt(np.einsum("fie,fie->fe", vectors, vectors))
        if not np.all(np.isfinite(lengths)):
            raise ValueError("Non-finite skin sample")
        return lengths

    def measure(self, posed, dt):
        if not np.isfinite(dt) or dt <= 0:
            raise ValueError("Non-positive frame interval")
        ratios = self.ratios(posed)
        frames, count = ratios.shape
        # The nearest-rank tails are computed per pose, before searching
        # for the largest local collapse and fastest interval in the clip.
        k = max(0, int(np.ceil(.05 * count)) - 1)
        tail = count - k - 1
        ordered = np.partition(ratios, [k, tail], axis=1)
        low, high = ordered[:, k], ordered[:, tail]
        i, j = int(low.argmin()), int(high.argmax())
        result = dict(edges=count, compressed_pct=100. * float(np.mean(ratios < .55)),
                      stretched_pct=100. * float(np.mean(ratios > 1.45)),
                      low_tail=float(low[i]), low_frame=i, high_tail=float(high[j]), high_frame=j,
                      change95="", change_frame="", peak_surface="", edge="")
        if frames > 1:
            change = np.abs(np.diff(ratios, axis=0)) * (17. / dt)
            fast = np.partition(change, tail, axis=1)[:, tail]
            t = int(fast.argmax())
            label, a, b = self.labels[int(change[t].argmax())]
            result.update(change95=float(fast[t]), change_frame=t+1, peak_surface=label, edge=f"{a}-{b}")
        return result


def weighted_parts(model, names, lod=0):
    """Visible surfaces with a checked weight for each distinct bone and vertex."""
    if lod < 0:
        raise ValueError("Invalid LOD")
    if model.bone_count != len(names) or len(set(names)) != len(names):
        raise ValueError("Model and skeleton bone tables differ")
    for surface in model.surfaces:
        if surface.flags & (ghoul2.BOLT | ghoul2.OFF) or surface.name.startswith("*"):
            continue
        if "_cap_" in surface.name or surface.name.endswith("_off"):
            continue
        if lod >= len(surface.lods):
            raise ValueError("Missing selected level of detail")
        part = surface.lods[lod]
        if not len(part.triangles) or not len(part.places):
            continue
        if np.any((part.bones[part.weights > 0] < 0) | (part.bones[part.weights > 0] >= len(names))):
            raise ValueError("Invalid skin bone index")
        weights = np.zeros((len(part.places), len(names)))
        for k in range(part.weights.shape[1]):
            valid = part.weights[:, k] > 0
            weights[valid, part.bones[valid, k]] += part.weights[valid, k]
        if (not np.all(np.isfinite(part.places)) or not np.all(np.isfinite(part.weights)) or
                np.any(part.weights < 0) or not np.allclose(weights.sum(1), 1., atol=.0002)):
            raise ValueError("Invalid vertex or weights")
        tri = part.triangles
        if np.any((tri < 0) | (tri >= len(weights))):
            raise ValueError("Invalid skin triangle")
        yield surface.name, part, weights


def gather(model, names, joint, side, lod=0):
    """Prepare weighted rest differences for every eligible edge of a visible surface."""
    if side not in ("l", "r") or joint not in JOINTS or lod < 0:
        raise ValueError("Invalid joint, side or LOD")
    focus = [names.index(side + child) for child in JOINTS[joint]]
    chunks, labels = [], []
    for label, part, weights in weighted_parts(model, names, lod):
        mask = weights[:, focus].sum(axis=1)
        if mask.max() < .5:
            continue
        tri = part.triangles
        pairs = np.concatenate([tri[:, [i, (i+1) % 3]] for i in range(3)])
        a, b = np.unique(np.sort(pairs, axis=1), axis=0).T
        length = np.linalg.norm(part.places[a] - part.places[b], axis=1)
        # Discard welds, rigid edges and very short texture seams. Restrict
        # the region by the weight on the far side of the joint, but retain
        # the full matrix of contributions when measuring a point.
        near = weights[:, focus[-2:] if joint == "elbow" else focus[-1:]].sum(axis=1)
        mix = np.abs(weights[a] - weights[b]).sum(axis=1)
        good = ((length > .38) & (mix > .045) & (mask[a]+mask[b] > 1.50) &
                (np.maximum(near[a], near[b]) > .05) & (np.minimum(near[a], near[b]) < .95))
        if not good.any():
            continue
        a, b = a[good], b[good]
        coords = np.column_stack((part.places, np.ones(len(weights))))
        wa = weights[a, :, None] * coords[a, None, :]
        wb = weights[b, :, None] * coords[b, None, :]
        chunks.append((wa - wb) / length[good, None, None])
        labels.extend((label, int(u), int(v)) for u, v in zip(a, b))
    if not chunks:
        return None
    diff = np.concatenate(chunks)
    ids = np.flatnonzero(np.any(diff != 0, axis=(0, 2)))
    return Edges(ids, diff[:, ids, :].reshape(len(diff), -1).T.copy(), labels)


def regions(model, names, lod=0):
    groups = {}
    for joint in JOINTS:
        for side in "rl":
            edge = gather(model, names, joint, side, lod)
            if edge is not None:
                groups[side + "_" + joint] = edge
    return groups
