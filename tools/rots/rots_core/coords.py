"""From the game's space to Jedi Academy's.

  game            +X right   +Y up       +Z forward   left-handed    row vectors
  Jedi Academy    +X left    -Y forward  +Z up        right-handed   (space of a model file)

(x, y, z) -> (-x, -z, y) * SCALE. This is a mirror, so rotations are changed as matrices (A^-1 * R * A) and every
triangle has to be turned round.
"""
import numpy as np

SCALE = 0.858          # Anakin's 74.6 units become the 64 of Jedi Academy's Kyle
AXES = np.array([[-1.0, 0, 0], [0, 0, 1], [0, -1, 0]])      # row vectors: v' = v @ AXES


def points(values, scale=SCALE):
    return np.asarray(values, float) @ AXES * scale


def directions(values):
    return np.asarray(values, float) @ AXES


def matrices(values, scale=SCALE):
    """[..., 4, 4] row-vector matrices of the game -> the same transforms in Jedi Academy's space, still for row vectors."""
    values = np.asarray(values, float)
    out = np.zeros_like(values)
    out[..., :3, :3] = AXES.T @ values[..., :3, :3] @ AXES
    out[..., 3, :3] = values[..., 3, :3] @ AXES * scale
    out[..., 3, 3] = 1
    return out


def triangles(values):
    return np.asarray(values)[:, [0, 2, 1]]
