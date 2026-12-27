"""Lossless local clip banks for the AnimForge packed pose viewer."""
import argparse
import base64
import hashlib
import json
import math
from pathlib import Path
import zlib

import numpy as np

from rots_core import ghoul2, ja


def joint_mode(flags, first, count):
    """Match Ghoul2's per-bone choice at both ends of a playback span."""
    modes = set()
    for flag in flags:
        mask = int(flag)
        minimum = mask >> 16
        for key in (first, first + max(0, count - 2)):
            modes.add(bool((mask & ghoul2.TURN_AT_JOINT) or
                           ((mask & ghoul2.TURN_FROM) and 0 < minimum <= key)))
    if len(modes) != 1:
        raise ValueError("Mixed interpolation inside the clip")
    return modes.pop()


def bank(model, animations, slots):
    """Compact one interpolation range. Aliases share the same packed words."""
    spans = {}
    spec = {}
    blocks = []
    position = 0
    joint = None
    for name in sorted(set(slots)):
        if name not in animations:
            raise ValueError("Unknown animation " + name)
        first, count, _, fps = animations[name]
        if (first < 0 or count < 1 or first + count > len(model.packed) or
                not math.isfinite(fps) or not fps):
            raise ValueError("Invalid span or speed for " + name)
        mode = joint_mode(model.flags, first, count)
        if joint is not None and joint != mode:
            raise ValueError("Export JA and joint-interpolated slots in separate banks")
        joint = mode
        key = (first, count)
        if key not in spans:
            spans[key] = position
            blocks.append(model.packed[first:first+count])
            position += count
        spec[name] = [spans[key], count, math.ceil(1000/abs(fps)), int(fps < 0)]
    if not spec:
        raise ValueError("Select at least one clip")
    words = np.ascontiguousarray(np.vstack(blocks), dtype="<u2")
    # Keep both bytes of every word, including signs near the wrap point.
    planes = words.view("u1").reshape(position, -1).T
    return dict(links=[int(p) for p in model.parents], joints=model.base[:, :, 3].tolist(),
                keys=spec, frames=position, data=base64.b64encode(zlib.compress(planes.tobytes())).decode("ascii"),
                hash=hashlib.sha256(words.tobytes()).hexdigest(), joint=joint)


def main(argv=None):
    from check_motion import read_library

    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("input", type=Path, help="Local JA PK3 or folder with _humanoid.gla and animation.cfg")
    cli.add_argument("output", type=Path, help="New local JSON file")
    cli.add_argument("slots", nargs="+", help="Named animation.cfg entries")
    opt = cli.parse_args(argv)
    raw, text = read_library(opt.input)
    result = bank(ghoul2.SkeletonFile.read(raw), ja.read_animations(text.decode("latin1")), opt.slots)
    payload = json.dumps(result, separators=(",", ":"), allow_nan=False)
    with opt.output.open("x", encoding="ascii") as output:
        output.write(payload + "\n")
    print(f"{len(result['keys'])} slots, {result['frames']} frames, SHA-256 {result['hash']}")


if __name__ == "__main__":
    main()
