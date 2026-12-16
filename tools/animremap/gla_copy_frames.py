#!/usr/bin/env python3
"""
gla_copy_frames.py TARGET.gla SOURCE.gla OUT.gla SRC_FRAME[:COUNT] [SRC_FRAME[:COUNT] ...]

Appends frames of SOURCE.gla to the end of TARGET.gla, byte for byte (the source frames' compressed bones are
added to the target's bone pool unchanged), and writes OUT.gla. Both files must have the same bones in the same
order (checked). Existing target frames keep their numbers; the new frames start at TARGET's frame count, which
is printed. A path can be "file.pk3::models/players/x/x.gla".

Used for the NicJK fast stance (2026-12-16): the reference humanoid's BOTH_SABERFAST_STANCE frame 48103, copied
twice - once for NicJK's animation_nicjk.cfg and once as NicSithSidious' own physically separate copy.
"""
import struct, sys, zipfile

HEADER = 100
COMP = 14


def read(spec):
    if "::" in spec:
        pk, inner = spec.split("::", 1)
        return zipfile.ZipFile(pk).read(inner)
    return open(spec, "rb").read()


def parse(data, label):
    ident, ver = struct.unpack_from("<4si", data, 0)
    if ident != b"2LGA" or ver != 6:
        sys.exit(f"{label}: not a version 6 GLA")
    _scale, n_frames, ofs_frames, n_bones, ofs_pool, ofs_skel, ofs_end = struct.unpack_from("<f6i", data, 72)
    names = []
    for i in range(n_bones):
        o = HEADER + struct.unpack_from("<i", data, HEADER + 4 * i)[0]
        names.append(data[o:o + 64].split(b"\0")[0].lower())
    return dict(data=data, frames=n_frames, ofs_frames=ofs_frames, bones=n_bones, ofs_pool=ofs_pool,
                ofs_end=ofs_end, names=names)


def frame_row(g, f):
    o = g["ofs_frames"] + f * g["bones"] * 3
    raw = g["data"][o:o + g["bones"] * 3]
    return [raw[3 * b] | (raw[3 * b + 1] << 8) | (raw[3 * b + 2] << 16) for b in range(g["bones"])]


def main():
    if len(sys.argv) < 5:
        sys.exit(__doc__)
    tgt = parse(read(sys.argv[1]), sys.argv[1])
    src = parse(read(sys.argv[2]), sys.argv[2])
    if tgt["names"] != src["names"]:
        sys.exit("the two files have different bones")
    pool = bytearray(tgt["data"][tgt["ofs_pool"]:tgt["ofs_end"]])
    pool_count = len(pool) // COMP
    lookup = {bytes(pool[i * COMP:(i + 1) * COMP]): i for i in range(pool_count)}
    new_rows = []
    for spec in sys.argv[4:]:
        first, _, count = spec.partition(":")
        first, count = int(first), int(count or 1)
        for f in range(first, first + count):
            if not 0 <= f < src["frames"]:
                sys.exit(f"source frame {f} out of range")
            row = []
            for idx in frame_row(src, f):
                entry = src["data"][src["ofs_pool"] + idx * COMP:src["ofs_pool"] + (idx + 1) * COMP]
                if entry not in lookup:
                    lookup[entry] = pool_count
                    pool += entry
                    pool_count += 1
                row.append(lookup[entry])
            new_rows.append(row)
    if pool_count >= 1 << 24:
        sys.exit("bone pool too large for 24-bit indices")
    frames = bytearray(tgt["data"][tgt["ofs_frames"]:tgt["ofs_frames"] + tgt["frames"] * tgt["bones"] * 3])
    for row in new_rows:
        for idx in row:
            frames += bytes((idx & 255, (idx >> 8) & 255, idx >> 16))
    head = bytearray(tgt["data"][:tgt["ofs_frames"]])
    ofs_pool = tgt["ofs_frames"] + len(frames)
    pad = (-ofs_pool) % 4
    ofs_pool += pad
    ofs_end = ofs_pool + len(pool)
    total = tgt["frames"] + len(new_rows)
    struct.pack_into("<i", head, 76, total)
    struct.pack_into("<i", head, 88, ofs_pool)
    struct.pack_into("<i", head, 96, ofs_end)
    with open(sys.argv[3], "wb") as fh:
        fh.write(head + frames + b"\0" * pad + pool)
    print(f"wrote {sys.argv[3]}: {total} frames; new frames {tgt['frames']} - {total - 1}")


if __name__ == "__main__":
    main()
