#!/usr/bin/env python3
"""
gla_compare.py A.gla B.gla [FIRST COUNT [FIRST_B]] - compare the bone data of frame ranges of two GLAs.

Decodes every frame's compressed bones (via each file's bone pool) and compares them byte for byte, bone by bone
(by bone index; both files must have the same bones in the same order). Prints how many frames differ.
Paths can point into a pk3: "file.pk3::models/players/x/x.gla".
"""
import struct, sys, zipfile
import numpy as np


def load(path):
    if "::" in path:
        pk, inner = path.split("::", 1)
        data = zipfile.ZipFile(pk).read(inner)
    else:
        data = open(path, "rb").read()
    assert data[:4] == b"2LGA", path
    numFrames, ofsFrames, numBones, ofsPool, ofsSkel, ofsEnd = struct.unpack_from("<6i", data, 76)
    idx = np.frombuffer(data, dtype=np.uint8, count=numFrames * numBones * 3, offset=ofsFrames).reshape(numFrames, numBones, 3).astype(np.uint32)
    idx = idx[:, :, 0] | (idx[:, :, 1] << 8) | (idx[:, :, 2] << 16)
    pool = np.frombuffer(data, dtype=np.uint8, count=((ofsEnd - ofsPool) // 14) * 14, offset=ofsPool).reshape(-1, 14)
    names = []
    for i in range(numBones):
        o = 100 + struct.unpack_from("<i", data, 100 + 4 * i)[0]
        names.append(data[o:o + 64].split(b"\0")[0].lower())
    return dict(frames=numFrames, bones=numBones, idx=idx, pool=pool, names=names)


def main():
    a, b = load(sys.argv[1]), load(sys.argv[2])
    first = int(sys.argv[3]) if len(sys.argv) > 3 else 0
    count = int(sys.argv[4]) if len(sys.argv) > 4 else min(a["frames"], b["frames"]) - first
    firstB = int(sys.argv[5]) if len(sys.argv) > 5 else first
    assert a["names"] == b["names"], "different bones"
    fa = a["pool"][a["idx"][first:first + count]]
    fb = b["pool"][b["idx"][firstB:firstB + count]]
    diff = (fa != fb).any(axis=(1, 2))
    print("%s: %d frames, %s: %d frames; compared %d frames from %d (B from %d): %d differ" % (
        sys.argv[1][-40:], a["frames"], sys.argv[2][-40:], b["frames"], count, first, firstB, int(diff.sum())))
    return 1 if diff.any() else 0


if __name__ == "__main__":
    sys.exit(main())
