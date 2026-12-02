"""Minimal reader for uncompressed scanline OpenEXR files (Blender multilayer, codec NONE), single- or multi-part.
read(path) -> {channel name: (h, w) float32}. In a multi-part file the part's name is put in front of the channel
name ("ViewLayer.Normal" + "." + "X"), which gives the same names as Blender's single-part layout."""
import struct
import numpy as np

SIZE = {0: 4, 1: 2, 2: 4}; DT = {0: "<u4", 1: "<f2", 2: "<f4"}


def _header(b, p):
    chans = []; dw = None; comp = None; name_ = None
    while b[p] != 0:
        e = b.index(b"\0", p); name = b[p:e].decode(); p = e + 1
        e = b.index(b"\0", p); p = e + 1
        size = struct.unpack_from("<i", b, p)[0]; p += 4; val = b[p:p + size]; p += size
        if name == "channels":
            q = 0
            while val[q] != 0:
                e = val.index(b"\0", q); cn = val[q:e].decode(); q = e + 1
                pt = struct.unpack_from("<i", val, q)[0]; q += 16; chans.append((cn, pt))
        elif name == "dataWindow":
            dw = struct.unpack("<4i", val)
        elif name == "compression":
            comp = val[0]
        elif name == "name":
            name_ = val.split(b"\0")[0].decode()
    return p + 1, chans, dw, comp, name_


def read(path):
    b = open(path, "rb").read(); assert b[:4] == b"\x76\x2f\x31\x01", "not EXR"
    multi = bool(struct.unpack_from("<I", b, 4)[0] & 0x1000)
    p = 8; parts = []
    while True:
        p, chans, dw, comp, nm = _header(b, p)
        assert comp == 0, "compressed"
        parts.append((chans, dw, nm))
        if not multi:
            break
        if b[p] == 0:
            p += 1; break
    out = {}; tables = []
    for chans, dw, nm in parts:
        h = dw[3] - dw[1] + 1
        tables.append(np.frombuffer(b, "<u8", h, p)); p += 8 * h
    for (chans, dw, nm), offs in zip(parts, tables):
        w = dw[2] - dw[0] + 1; h = dw[3] - dw[1] + 1
        pre = (nm + ".") if (multi and nm) else ""
        arr = {cn: np.zeros((h, w), np.float32) for cn, _ in chans}
        for o in offs:
            q = int(o) + (4 if multi else 0)
            y = struct.unpack_from("<i", b, q)[0] - dw[1]; q += 8
            for cn, pt in chans:
                arr[cn][y] = np.frombuffer(b, DT[pt], w, q); q += w * SIZE[pt]
        for cn, a in arr.items():
            out[pre + cn if not cn.startswith(pre) else cn] = a
    return out
