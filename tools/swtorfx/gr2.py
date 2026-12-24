"""Reads SWTOR's .gr2 models (GAWB, version 5): meshes with positions, normals, texture coordinates and materials.

The layout was read off the files. All offsets are 64 bits wide and little-endian:
  0x00 "GAWB", version (5, 3), 0x10 what follows, 0x18 meshes, 0x1a materials, 0x1c bones, 0x20 bounds,
  0x50 list of all offsets, 0x58 mesh table, 0x60 material names, 0x68 bones
  mesh (0x40 bytes): name, -, pieces, bones used, vertex format, vertex size, vertices, indices, then the offsets of vertices, pieces, indices, bones
  piece (0x30 bytes): first triangle, triangles, material, -, bounds
"""
import struct
from typing import List, NamedTuple

import numpy as np

from .nodexml import FormatError

MAX_VERTICES = 1 << 22


class Piece(NamedTuple):
    material: str               # a name; the file is /art/shaders/materials/<name>.mat
    triangles: np.ndarray       # n x 3 indices into the mesh


class Mesh(NamedTuple):
    name: str
    flags: int
    stride: int
    pos: np.ndarray             # n x 3, in units of 10 m
    normal: np.ndarray          # n x 3, or empty
    color: np.ndarray           # n x 4 from 0 to 1, or empty
    uvs: List[np.ndarray]       # up to three sets of n x 2: one for each layer of an animated material
    skinned: bool
    pieces: List[Piece]


def _name(d: bytes, at: int) -> str:
    if not 0 < at < len(d):
        raise FormatError(f"a name lies outside the file ({at})")
    end = d.find(b"\0", at, at + 256)
    if end < 0:
        raise FormatError("a name has no end")
    return d[at:end].decode("latin-1")


def read(d: bytes) -> List[Mesh]:
    if len(d) < 0x70 or d[:4] != b"GAWB":
        raise FormatError("not a .gr2 model")
    if struct.unpack_from("<I", d, 4)[0] != 5:
        raise FormatError(f"version {struct.unpack_from('<I', d, 4)[0]} is not known")
    meshes, materials = struct.unpack_from("<HH", d, 0x18)
    at_mesh, at_mat = struct.unpack_from("<QQ", d, 0x58)
    if meshes and at_mesh + 0x40 * meshes > len(d) or materials and at_mat + 8 * materials > len(d):
        raise FormatError("a table lies outside the file")
    mats = [_name(d, x) for x in struct.unpack_from(f"<{materials}Q", d, at_mat)] if materials else []
    out = []
    for i in range(meshes):
        name, _, pieces, _, flags, stride, nv, ni, pv, pp, pi, _ = struct.unpack_from("<QfHHIIIIQQQQ", d, at_mesh + 0x40 * i)
        if nv > MAX_VERTICES or stride < 12 or pv + nv * stride > len(d) or pi + ni * 2 > len(d) or pp + 0x30 * pieces > len(d):
            raise FormatError(f"mesh {i} lies outside the file")
        raw = np.frombuffer(d, np.uint8, nv * stride, pv).reshape(nv, stride)
        col = lambda a, n, t: raw[:, a:a + n].copy().view(t)
        idx = np.frombuffer(d, "<u2", ni, pi).astype(np.int32)
        if ni and nv and idx.max() >= nv:
            raise FormatError(f"mesh {i} has an index of {idx.max()} with {nv} vertices")
        skinned, at = bool(flags & 0x100), 12
        at += 8 if skinned else 0
        normal, uvs = np.empty((0, 3), np.float32), []
        if flags & 2 and stride >= at + 4:
            normal = (col(at, 4, np.uint8)[:, :3].astype(np.float32) - 127) / 128
            at += 8                                                                     # and the tangent
        color = np.empty((0, 4), np.float32)
        if flags & 0x10 and stride >= at + 4:
            color = col(at, 4, np.uint8).astype(np.float32) / 255
            at += 4
        for bit in (0x20, 0x40, 0x80):
            if flags & bit and stride >= at + 4:
                uvs.append(col(at, 4, "<f2").astype(np.float32))
                at += 4
        ps = []
        for k in range(pieces):
            first, count, mat, _ = struct.unpack_from("<IIiI", d, pp + 0x30 * k)
            if (first + count) * 3 > ni:
                raise FormatError(f"mesh {i} piece {k} has too many triangles")
            ps.append(Piece(mats[mat] if 0 <= mat < len(mats) else mats[k] if k < len(mats) else "", idx[first * 3:(first + count) * 3].reshape(-1, 3)))
        out.append(Mesh(_name(d, name), flags, stride, col(0, 12, "<f4").astype(np.float32), normal, color, uvs, skinned, ps))
    return out
