"""Puts frames of a .gla in the place of others and drops every pose that is then unused.

  python gla_vanilla_frames.py IN.gla OUT.gla TO:COUNT=FROM:LENGTH ...

The COUNT frames from TO on show the LENGTH frames from FROM on, stretched or pressed to the new length. All frame numbers stay.
NicJK's own humanoid is made with it: what came from other games is Jedi Academy's own again in the file that NicJK ships."""
import struct
import sys

import numpy as np


def main(source, target, *changes):
    data = open(source, 'rb').read()
    frames, at_frames, bones, at_pool, at_skeleton, end = struct.unpack_from('<6i', data, 76)
    index = np.frombuffer(data, np.uint8, frames * bones * 3, at_frames).reshape(frames, bones, 3).astype(np.int64)
    index = index[..., 0] | index[..., 1] << 8 | index[..., 2] << 16
    pool = np.frombuffer(data, np.uint8, (end - at_pool) // 14 * 14, at_pool).reshape(-1, 14)
    if not at_skeleton < at_frames < at_pool or end != len(data):
        sys.exit('this layout is not known')
    new = index.copy()
    for change in changes:
        (to, count), (first, length) = (map(int, part.split(':')) for part in change.split('='))
        new[to:to + count] = index[[first + i * length // count for i in range(count)]]
    used, places = np.unique(new, return_inverse=True)
    places = places.reshape(-1)
    packed = np.empty((places.size, 3), np.uint8)
    packed[:, 0], packed[:, 1], packed[:, 2] = places & 255, places >> 8 & 255, places >> 16
    body, poses = packed.tobytes(), pool[used].tobytes()
    body += b'\0' * (-len(body) % 4)
    poses += b'\0' * (-len(poses) % 4)
    head = bytearray(data[:at_frames])
    struct.pack_into('<6i', head, 76, frames, at_frames, bones, at_frames + len(body), at_skeleton, at_frames + len(body) + len(poses))
    with open(target, 'wb') as out:
        out.write(bytes(head) + body + poses)
    same = (pool[used][places].reshape(frames, bones, 14) == pool[new]).all()
    changed = (pool[new] != pool[index]).any(axis=(1, 2))
    print('%d frames, %d of them changed, %d of %d poses kept, every frame as wanted: %s' % (frames, changed.sum(), len(used), len(pool), same))


if __name__ == '__main__':
    main(*sys.argv[1:])
