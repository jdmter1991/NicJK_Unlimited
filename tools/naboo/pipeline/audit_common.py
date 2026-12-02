"""Shared readers for the fidelity audit (tools/audit_*.py)."""
import json, os, struct
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
CFG = json.load(open(os.path.join(HERE, "naboo_config.json"), encoding="utf-8"))
UPM = float(CFG["units_per_metre"]); ORG = np.array(CFG["origin_m"], np.float64)

VERT = np.dtype([("xyz", "<f4", 3), ("n", "<f4", 3), ("st", "<f4", 2)])
MESH = np.dtype([("fv", "<u4"), ("nv", "<u4"), ("fi", "<u4"), ("ni", "<u4"), ("nl", "<u4"), ("lf", "<u4", 3), ("ln", "<u4", 3),
                 ("c", "<f4", 3), ("r", "<f4")])
SUB = np.dtype([("mat", "<u4"), ("first", "<u4"), ("num", "<u4"), ("pad", "<u4")])
INST = np.dtype([("mesh", "<u4"), ("m", "<f4", 12), ("c", "<f4", 3), ("r", "<f4")])
MAT = np.dtype([("shader", "S64"), ("tint", "<f4", 3), ("flags", "<u4")])


class TWorld:
    """maps/<name>.tworld, file version 2 (docs/WORLD_FORMAT.md). Positions in game units."""

    def __init__(self, path):
        f = np.memmap(path, mode="r")
        hdr = struct.unpack_from("<4sIIIIIII6ff9f2I2f", f, 0)
        assert hdr[0] == b"TWLD" and hdr[1] == 2, hdr[:2]
        nmat, nmesh, nsub, ninst, nv, ni = hdr[2:8]
        self.mins = np.array(hdr[8:11]); self.maxs = np.array(hdr[11:14]); self.upm = hdr[14]
        off = struct.calcsize("<4sIIIIIII6ff9f2I2f")
        self.materials = np.frombuffer(f, MAT, nmat, off); off += nmat * MAT.itemsize
        self.meshes = np.frombuffer(f, MESH, nmesh, off); off += nmesh * MESH.itemsize
        self.subs = np.frombuffer(f, SUB, nsub, off); off += nsub * SUB.itemsize
        self.inst = np.frombuffer(f, INST, ninst, off); off += ninst * INST.itemsize
        self.verts = np.frombuffer(f, VERT, nv, off); off += nv * VERT.itemsize
        self.index = np.frombuffer(f, "<u4", ni, off)
        self.shader = [m["shader"].split(b"\0")[0].decode("ascii") for m in self.materials]

    def lod(self, mi, level=0):
        """(vertex slice of the mesh, triangles (n,3) into that slice, material per triangle) of one detail level"""
        m = self.meshes[mi]
        v = self.verts[m["fv"]:m["fv"] + m["nv"]]
        tris = []; mats = []
        for s in self.subs[m["lf"][level]:m["lf"][level] + m["ln"][level]]:
            ix = self.index[m["fi"] + s["first"]:m["fi"] + s["first"] + s["num"]].reshape(-1, 3)
            tris.append(ix); mats.append(np.full(len(ix), s["mat"], np.int64))
        if not tris:
            return v, np.zeros((0, 3), np.int64), np.zeros(0, np.int64)
        return v, np.concatenate(tris).astype(np.int64), np.concatenate(mats)

    def matrix(self, ii):
        """3 x 4 of an instance: world = R @ local + t (game units)"""
        m = self.inst[ii]["m"].astype(np.float64).reshape(3, 4)
        return m[:, :3], m[:, 3]


def units_to_m(p):
    return np.asarray(p, np.float64) / UPM + ORG


def m_to_units(p):
    return (np.asarray(p, np.float64) - ORG) * UPM
