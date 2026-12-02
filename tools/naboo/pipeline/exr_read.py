"""Minimal reader for uncompressed scanline OpenEXR files with 32-bit float channels (Blender multilayer, codec NONE).
read(path) -> {channel name: (h, w) float32}"""
import struct
import numpy as np


def read(path):
    b = open(path, "rb").read(); assert b[:4] == b"\x76\x2f\x31\x01", "not EXR"
    p = 8; chans = []; dw = None; comp = None
    while b[p] != 0:
        e = b.index(b"\0", p); name = b[p:e].decode(); p = e + 1
        e = b.index(b"\0", p); typ = b[p:e].decode(); p = e + 1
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
    p += 1; assert comp == 0, "compressed"; w = dw[2] - dw[0] + 1; h = dw[3] - dw[1] + 1
    offs = np.frombuffer(b, "<u8", h, p)
    size = {0: 4, 1: 2, 2: 4}; dt = {0: "<u4", 1: "<f2", 2: "<f4"}
    out = {cn: np.zeros((h, w), np.float32) for cn, _ in chans}
    for o in offs:
        y = struct.unpack_from("<i", b, int(o))[0] - dw[1]; q = int(o) + 8
        for cn, pt in chans:
            out[cn][y] = np.frombuffer(b, dt[pt], w, q); q += w * size[pt]
    return out
