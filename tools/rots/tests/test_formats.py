"""Checks without any game file: small files are built here byte by byte, then read back."""
import contextlib
import io
import os
import struct
import sys
import tempfile
import unittest
from unittest import mock

import numpy as np

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))

from rots_core import attach, ban, bnm, coords, ghoul2, msh, pak, skeleton, stx, tables  # noqa: E402
import rots                                                                          # noqa: E402
from rots_core.common import FormatError                                             # noqa: E402
from rots_core.game import Game                                                      # noqa: E402


def u32(*values):
    return struct.pack('<%dI' % len(values), *values)


def text(value):
    return u32(len(value) + 1) + value.encode() + b'\0'


# ------------------------------------------------------------------------------------------------------------- archives
def level_archive(files, segmented=()):
    """files: [(name, type, bytes, in the image block)]; segmented: [(name, type, segment)]"""
    folders, strings = [], []
    head = bytearray(struct.pack('<7I', pak.VERSION, 0, 1 if segmented else 0, len(segmented),
                                 sum(f[3] for f in files), 0, 0))
    for name in [f[0] for f in files] + [s[0] for s in segmented]:
        folder, _, stem = name.rpartition('\\')
        folders += [folder] if folder not in folders else []
        strings.append(stem.rsplit('.', 1)[0])
    blob = b''.join(s.encode() + b'\0' for s in strings)
    offsets, at = [], 0
    for s in strings:
        offsets.append(at)
        at += len(s) + 1
    head += u32(len(blob), 0, len(blob), 8090, len(strings), *offsets) + blob
    head += u32(64, 0, len(folders))
    for folder in folders:
        head += folder.encode().ljust(34, b'\0') + struct.pack('<hh', -1, -1)
    head += struct.pack('<i', -1)
    image, places = b'', {}
    for name, _, body, in_image in files:
        if in_image:
            places[name] = (len(image), len(body))
            image += body.ljust((len(body) + 15) & ~15, b'\0')

    def entry(at, name, type_id, body, segment, place):
        raw = name.encode() + b'\0'
        size = 48 + len(raw) + len(body)
        return struct.pack('<6I', 1, at, size, len(body), 0, len(raw)) + raw + \
            struct.pack('<IIIiii', 0, segment >= 0, type_id, segment, *place) + body
    for i, (name, type_id, body, in_image) in enumerate(files):
        head += entry(len(head), name, type_id, b'' if in_image else body, -1, places.get(name, (-1, -1)))
        if i == 0:                                     # the image block interrupts the stream
            head += b'\0' * (-len(head) % 64)
            struct.pack_into('<2I', head, 0x14, len(head), len(image))
            head += image
    for name, type_id, segment in segmented:
        head += entry(len(head), name, type_id, b'', segment, (-1, -1))
    return bytes(head), folders, strings


def segment_archive(records):
    """records: [(type, short name, folder number, string number, body)]"""
    out = bytearray(0x800)
    for type_id, short, folder, string, body in records:
        size = (0x30 + len(body) + 0x7FF) & ~0x7FF
        out += short.encode().ljust(32, b'\0') + struct.pack('<IIIHH', type_id, len(out) + size, size, folder, string) + body
        out += b'\0' * (-len(out) % 0x800)
    struct.pack_into('<8I', out, 0, len(records), len(out), len(out), 0, 0, pak.VERSION, 1, len(out) - 0x800)
    return bytes(out)


def texture(width, height, fmt, pixels, name='probe'):
    head = bytearray(0x184)
    head[:4] = b'STX\0'
    struct.pack_into('<6I', head, 4, 4, 3, width, height, width, height)
    struct.pack_into('<2I', head, 0x24, 1, 1)
    struct.pack_into('<3I', head, 0x34, 0x80 + len(pixels), 0x80, fmt)
    head[0x40:0x40 + len(name)] = name.encode()
    return bytes(head) + pixels


class Archive(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        root = os.path.join(self.temporary.name, 'disc')
        os.makedirs(os.path.join(root, 'PAK'))
        open(os.path.join(root, 'Default.xbe'), 'wb').close()
        self.files = [('Gameinfo\\bonename.txt', 41, b'"origin"\r\n', False), ('animation\\a\\one.bnm', 10, b'image one' * 9, True),
                      ('animation\\a\\two.bnm', 10, b'image two' * 5, True), ('meshes\\x\\x.msh', 4, b'mesh', False)]
        self.picture = texture(4, 4, stx.DXT1, struct.pack('<HHI', 0xF800, 0x001F, 0))
        data, folders, strings = level_archive(self.files, [('meshes\\x\\skin.stx', 0, 0)])
        self.level = os.path.join(root, 'PAK', 'res_test.pak')
        with open(self.level, 'wb') as out:
            out.write(data)
        with open(os.path.join(root, 'PAK', 'res_test_seg00.pak'), 'wb') as out:
            out.write(segment_archive([(0, 'skin', folders.index('meshes\\x'), strings.index('skin'), self.picture)]))
        self.root = root

    def test_every_kind_of_storage(self):
        cache = os.path.join(self.temporary.name, 'cache')
        for _ in range(2):                             # the second time from the cache
            with Game(self.temporary.name, cache) as game:
                self.assertEqual(game.problems, [])
                for name, type_id, body, _ in self.files:
                    self.assertEqual(game.read(name.upper().replace('\\', '/')), body)
                    self.assertEqual(game.info(name)[1], type_id)
                self.assertEqual(game.read('meshes\\x\\skin.stx'), self.picture)
                self.assertEqual(game.names('animation\\*.bnm'), ['animation\\a\\one.bnm', 'animation\\a\\two.bnm'])
                self.assertRaises(KeyError, game.read, 'nothing\\here')

    def test_damaged_archives_are_reported(self):
        with open(self.level, 'rb') as handle:
            data = handle.read()
        for cut in (0x10, 0x40, len(data) // 2, len(data) - 3):
            with open(self.level, 'wb') as out:
                out.write(data[:cut])
            with Game(self.temporary.name) as game:
                self.assertEqual(len(game.problems), 1, cut)

    def test_folder_without_a_game(self):
        self.assertRaises(FormatError, Game, os.path.join(self.root, 'PAK'))

    def test_command_line_never_writes_into_the_game(self):
        """On the made-up disc in the temporary folder, so that a mistake can do no harm."""
        before = sorted(os.path.join(d, f) for d, _, files in os.walk(self.root) for f in files)
        out, cache = os.path.join(self.temporary.name, 'out'), os.path.join(self.temporary.name, 'cache')

        def run(*arguments):
            return rots.main(['--cache', cache] + list(arguments))
        with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()) as errors:
            for folder in (self.root, os.path.join(self.root, 'new'), os.path.join(self.root.upper(), 'pak', '..', 'new')):
                self.assertEqual(run('extract', self.root, '*', '-o', folder), 2)
                self.assertIn('only read', errors.getvalue())
            self.assertEqual(run('extract', self.root, '*.stx', '--png', '-o', out), 0)
            self.assertEqual(run('check', self.root), 0)
            self.assertEqual(run('show', self.root, 'no such thing'), 2)
        self.assertEqual(sorted(os.path.join(d, f) for d, _, files in os.walk(self.root) for f in files), before)
        self.assertTrue(os.path.isfile(os.path.join(out, 'meshes', 'x', 'skin.png')))

    def test_command_line_never_writes_into_source_code(self):
        source = os.path.join(self.temporary.name, 'source')
        os.makedirs(os.path.join(source, '.git'))
        with contextlib.redirect_stderr(io.StringIO()) as errors:
            self.assertEqual(rots.main(['--cache', '', 'extract', self.root, '*', '-o', os.path.join(source, 'a', 'b')]), 2)
        self.assertIn('source code', errors.getvalue())
        self.assertEqual(os.listdir(source), ['.git'])

    def test_index_in_use_by_another_process(self):
        cache = os.path.join(self.temporary.name, 'cache')
        with mock.patch('os.replace', side_effect=PermissionError):
            with Game(self.temporary.name, cache) as game:
                self.assertEqual(game.read('meshes\\x\\x.msh'), b'mesh')
        self.assertEqual(os.listdir(cache), [])


# --------------------------------------------------------------------------------------------------- meshes, animations
def array(items):
    return struct.pack('<ii', len(items), len(items)) + b''.join(items)


def mesh_file(bones, palette, vertices, strip, version=0xA0042):
    """bones: [(name, parent, position)] without any turn; vertices: [(position, [(palette slot, weight)])]"""
    raw = b''
    for position, skin in vertices:
        skin = (skin + [(0, 0)] * 4)[:4]
        raw += struct.pack('<3f4B2f', *position, 128, 255, 128, 0, 0.25, 0.75) + bytes(w for _, w in skin) + \
            bytes(3 * s for s, _ in skin) + b'\0\0\0\xff'
    offsets = bytearray([0xFF] * 11)
    offsets[0], offsets[1], offsets[3], offsets[6], offsets[7], offsets[10] = 0, 12, 16, 24, 28, 32
    fmt = bytearray(35)
    fmt[0x16:0x21], fmt[0x22] = offsets, 36
    prim = array([struct.pack('<H', b) for b in palette]) + array([struct.pack('<H', i) for i in strip]) + \
        struct.pack('<IIHhI', 1, 0, len(vertices), 1, 0)
    layers = struct.pack('<B4hI', 255, 0, 0, 0, 0, 1) + struct.pack('<B4hI', 0, 0, 0, 0, 0, 0) * 3
    group = struct.pack('<IIffBI', 0, 0xFF000000, 0, 0, 0, 1) + layers + u32(1) + bytes(fmt) + \
        struct.pack('<i', len(vertices)) + raw + array([prim])
    table = lambda name: u32(len(name) + 1, 0, len(name) + 1) + array([u32(0)]) + name.encode() + b'\0'
    mesh = b'Base'.ljust(32, b'\0') + struct.pack('<4f4IIiI', 0, 0, 0, 1, 0, 0, 0, 1, 0, 1, 0) + u32(1) + array([]) + \
        array([group]) + table('skin_a') + table('material') + array([]) + array([b'\0' * 56]) + bytes(24) + u32(0, 0, 0)
    unit = struct.pack('<12f', 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0)
    bone = [n.encode().ljust(32, b'\0') + struct.pack('<12f', 1, 0, 0, 0, 1, 0, 0, 0, 1, *(-c for c in at)) + struct.pack('<h', p)
            for n, p, at in bones]
    model = text('body') + u32(0) + array([mesh]) + array(bone) + unit + unit + array([])
    return u32(msh.MAGIC, version) + array([]) + array([model]) + u32(0)


def animation_file(tracks, ticks, mode=10, auxiliary=None):
    """tracks: [(bone number, [(tick, quaternion)], [(tick, position)])] with float keys; auxiliary: {slot: (parent, ...)}"""
    table = 0x80
    body, at, places = bytearray(), table + 4 * len(tracks), []

    def keys(turns, moves):
        return b''.join(struct.pack('<4fH', *q, t) for t, q in turns), b''.join(struct.pack('<3fH', *p, t) for t, p in moves)
    for bone, turns, moves in tracks:
        a, b = keys(turns, moves)
        places.append(at + len(body))
        body += struct.pack('<IHHI', 0, len(turns), len(moves), 0) + bytes(6) + bytes([0xFF, 0]) + \
            struct.pack('<iiHH', 32, 32 + len(a), bone, 0) + a + b
    slots = [-1] * 6
    for slot, (parent, turns, moves) in (auxiliary or {}).items():
        a, b = keys(turns, moves)
        slots[slot] = at + len(body)
        body += struct.pack('<IHHHBB', 0, parent, len(moves), len(turns), 0xFF, 0) + bytes(24) + bytes(8) + \
            struct.pack('<ii', 52 + len(a), 52) + a + b
    head = u32(0) + b'Probe_Clip'.ljust(32, b'\0') + struct.pack('<IHBBHHI', 0x41000000, ticks, mode, 10, len(tracks), 0, table)
    head += struct.pack('<6i', *slots) + bytes(48) + struct.pack('<i', -1)
    return head + u32(*places) + bytes(body)


HALF = np.sqrt(0.5)
BONES = [('root_g', -1, (0, 40, 0)), ('spine_g', 0, (0, 50, 0)), ('wrist_R_g', 1, (10, 50, 0))]
NAMES = bnm.BoneNames('"origin"\n\n"root_g"\n"spine_g"\n"wrist_R_g"\n')


class MeshAndPose(unittest.TestCase):
    def setUp(self):
        # palette slot 0 = bone 2, slot 1 = bone 1: a reader that takes slots for bones fails here
        self.data = mesh_file(BONES, [2, 1], [((0, 0, 0), [(0, 255)]), ((1, 0, 0), [(1, 255)]), ((0, 1, 0), [(0, 51), (1, 204)]),
                                              ((1, 1, 0), [(1, 255)])], [0, 1, 2, 3])
        self.model = msh.MeshFile(self.data).models[0]
        self.bones = skeleton.Skeleton(self.model.bones)

    def test_mesh(self):
        mesh = self.model.meshes[0]
        group = mesh.groups[0]
        self.assertEqual((mesh.name, group.layers[0].texture, group.layers[1].texture), ('Base', 'skin_a', None))
        bones, weights = group.skin
        self.assertEqual(bones.tolist(), [[2, 0, 0, 0], [1, 0, 0, 0], [2, 1, 0, 0], [1, 0, 0, 0]])
        np.testing.assert_allclose(weights[2], [0.2, 0.8, 0, 0])
        self.assertEqual(group.triangles().tolist(), [[0, 1, 2], [1, 3, 2]])        # the odd triangle is turned round
        np.testing.assert_allclose(group.uvs[0], [0.25, 0.75])
        self.assertEqual([b.parent for b in self.model.bones], [-1, 0, 1])

    def test_a_short_file_is_refused(self):
        for cut in (4, 40, len(self.data) // 2, len(self.data) - 1):
            self.assertRaises(FormatError, msh.MeshFile, self.data[:cut])
        self.assertRaises(FormatError, msh.MeshFile, self.data + b'\0')

    def test_pose(self):
        """The rules of the engine: the first bone takes its track as it is, the others add it to the rest position."""
        still = [(0, (0, 0, 0, 1))]
        data = animation_file([(0, [], [(0, (0, 0, 0)), (10, (0, 0, 100))]), (1, still, [(0, (0, 30, 0))]),
                               (2, [], [(0, (0, 5, 0))]), (3, still, [])], 11,
                              auxiliary={bnm.RIGHT_HAND: (3, still, [(0, (0, 0, 2))])})
        clip = bnm.Animation(data)
        self.assertEqual((clip.name, clip.ticks, clip.seconds), ('Probe_Clip', 11, 10 / 60))
        pose = skeleton.Pose(self.bones, clip, NAMES, [0, 5, 10])
        np.testing.assert_allclose(pose.world[:, 0, 3, :3], [[0, 30, 0], [0, 30, 50], [0, 30, 100]])
        np.testing.assert_allclose(pose.world[1, 1, 3, :3], [0, 45, 50])
        np.testing.assert_allclose(pose.world[1, 2, 3, :3], [10, 45, 50])
        np.testing.assert_allclose(pose.weapon(bnm.RIGHT_HAND)[1, 3, :3], [10, 45, 52])
        np.testing.assert_allclose(pose.standing()[2, 0, 3, :3], [0, 30, 0], atol=1e-12)
        self.assertIsNone(pose.weapon(bnm.LEFT_HAND))

    def test_turns_go_the_short_way(self):
        turn = [(0, (0, 0, 0, 1)), (10, (0, -HALF, 0, -HALF))]          # the same turn as (0, HALF, 0, HALF)
        clip = bnm.Animation(animation_file([(0, turn, []), (1, [], [])], 11))
        pose = skeleton.Pose(self.bones, clip, NAMES)
        self.assertAlmostEqual(abs(pose.heading()[5]), 45, places=6)
        self.assertAlmostEqual(abs(pose.heading()[10]), 90, places=6)

    def test_root_modes(self):
        class Record:
            floor, curve_t, curve = -3.0, np.array([0, 10]), np.array([0.0, 20.0])
        tracks = [(0, [], []), (1, [], [(0, (0, 30, 0))])]
        height = {}
        for mode in (skeleton.LEAVE_TRANSLATION, skeleton.LOCK_TO_GROUND, skeleton.REMOVE_TRANSLATION, 10):
            pose = skeleton.Pose(self.bones, bnm.Animation(animation_file(tracks, 11, mode)), NAMES, binding=Record)
            height[mode] = (pose.origin[10, 3, 1], pose.world[10, 0, 3, 1])
        self.assertEqual(height, {0: (20, 30), 1: (0, 33), 2: (37, 70), 10: (0, 30)})

    def test_unknown_bones_are_named(self):
        clip = bnm.Animation(animation_file([(0, [], []), (1, [], [])], 2))
        names = bnm.BoneNames('origin\nsomething_else')
        self.assertEqual(skeleton.Pose(self.bones, clip, names).unknown, ['something_else'])

    def test_damaged_animations_are_refused(self):
        data = animation_file([(0, [(0, (0, 0, 0, 1)), (4, (0, 0, 0, 1))], [])], 5)
        self.assertRaises(FormatError, bnm.Animation, data[:-1])
        self.assertRaises(FormatError, bnm.Animation, data[:0x40])
        twice = animation_file([(0, [(4, (0, 0, 0, 1)), (4, (0, 0, 0, 1))], [])], 5)
        self.assertRaises(FormatError, bnm.Animation, twice)


class PackedKeys(unittest.TestCase):
    def test_bits_run_from_the_highest(self):
        # codec 3 for turns: 4, 5 and 5 bits, then 10 bits of time
        word = 0b1111_00000_11111 << 10 | 700
        keys = np.frombuffer(word.to_bytes(3, 'big'), np.uint8).reshape(1, 3)
        np.testing.assert_allclose(bnm._unpack(keys, (4, 5, 5)), [[1, 0, 1]])
        self.assertEqual(bnm._times(keys, 3, 11, 16)[0], 700)


class SmallFormats(unittest.TestCase):
    def test_name_hash(self):
        self.assertEqual(ban.name_hash(''), 1)
        self.assertEqual(ban.name_hash('ab'), 97 * 32 + 98 + 1)
        self.assertNotEqual(ban.name_hash('Ab'), ban.name_hash('ab'))

    def test_collision_shapes(self):
        shape = lambda name, *numbers: u32(len(name)) + name.encode() + u32(0) + struct.pack('<%df' % len(numbers), *numbers)
        data = u32(0x18, 1) + shape('s', 1, 2, 3, 4) + u32(0, 0, 1) + shape('blade', 12.5, 0, 9.5, 0, 0, 34.5, 0)
        found = attach.collision_shapes(data)
        self.assertEqual(found['sphere'], [('s', (1, 2, 3, 4))])
        self.assertEqual(found['capsule'], [('blade', (12.5, 0, 9.5, 0, 0, 34.5, 0))])
        self.assertRaises(FormatError, attach.collision_shapes, data + b'\0')

    def test_textures(self):
        red_blue = stx.Texture(texture(4, 4, stx.DXT1, struct.pack('<HHI', 0xF800, 0x001F, 0x00000001))).rgba()
        self.assertEqual(red_blue[0, 0].tolist(), [0, 0, 255, 255])
        self.assertEqual(red_blue[0, 1].tolist(), [255, 0, 0, 255])
        glass = stx.Texture(texture(4, 4, stx.DXT5, bytes([200, 100, 1, 0, 0, 0, 0, 0]) + struct.pack('<HHI', 0xF800, 0, 0))).rgba()
        self.assertEqual((glass[0, 0, 3], glass[0, 1, 3]), (100, 200))
        swizzled = np.arange(16, dtype='<u4').tobytes()
        self.assertEqual(stx.Texture(texture(4, 4, stx.BGRA, swizzled)).rgba()[:, :, 2].tolist(),
                         [[0, 1, 4, 5], [2, 3, 6, 7], [8, 9, 12, 13], [10, 11, 14, 15]])
        self.assertRaises(FormatError, stx.Texture, texture(8, 8, stx.DXT1, bytes(8)))
        self.assertTrue(stx.png(red_blue).startswith(b'\x89PNG'))

    def test_tables(self):
        attack = tables.attack_table('a_X,State,Damage,//note\n//Standing\nFast_One,!,20,text\n(Fast_One_Hit2),,10\n')
        self.assertEqual(attack['rows'], [{'name': 'Fast_One', 'section': 'Standing', 'State': '!', 'Damage': '20'},
                                          {'name': '(Fast_One_Hit2)', 'section': 'Standing', 'Damage': '10'}])
        react = tables.reaction_table('r_X\n//SET 1\nREACTION,Fast_One,1\nREACTION,Two,2\nAttacker,Move,Reaction\n'
                                      'default,,Stand\n!,1,Fall\nEND\nREACTION,Three,1\nAttacker,Move,Reaction\ndefault\n!,1,Hop\nENDFILE\nx,1,y\n')
        self.assertEqual([s['moves'] for s in react], [{'Fast_One': '1', 'Two': '2'}, {'Three': '1'}])
        self.assertEqual(react[0]['default'], {'Reaction': 'Stand'})
        # the first line of a body table is the default too, though it does not say so
        body = tables.reaction_table('b_X\nREACTION\nLevel,Location,Reaction,Tween\n,,,0\n//Hits\n1,FRONT,Stagger,\n!,,,3\n')
        self.assertEqual(body[0]['default'], {'Tween': '0'})
        self.assertEqual([rule['Level'] for rule in body[0]['rules']], ['1', '!'])
        self.assertEqual([r['Reaction'] for s in react for r in s['rules']], ['Fall', 'Hop'])


class Axes(unittest.TestCase):
    def test_directions(self):
        """Up stays up, forward becomes -Y, the right side becomes -X."""
        np.testing.assert_allclose(coords.points([[0, 1, 0], [0, 0, 1], [1, 0, 0]], 1), [[0, 0, 1], [0, -1, 0], [-1, 0, 0]])

    def test_a_moved_point_stays_the_same_point(self):
        turn = np.eye(4)
        turn[:3, :3] = skeleton.rotation_matrices([[0.5, 0.5, 0.5, 0.5]])[0]
        turn[3, :3] = (3, 4, 5)
        point = np.array([1.0, 2, 3, 1])
        there = coords.points((point @ turn)[:3])
        converted = coords.matrices(turn)
        np.testing.assert_allclose((np.append(coords.points(point[:3]), 1) @ converted)[:3], there)


class Ghoul2(unittest.TestCase):
    @staticmethod
    def turns(count, seed):
        q = np.random.default_rng(seed).normal(size=(count, 4))
        return q / np.linalg.norm(q, axis=1, keepdims=True)

    def matrices(self, *shape, seed=1, reach=40):
        count = int(np.prod(shape))
        out = np.empty((count, 3, 4))
        out[:, :, :3] = ghoul2._rotations(self.turns(count, seed))
        out[:, :, 3] = np.random.default_rng(seed + 100).uniform(-reach, reach, (count, 3))
        return out.reshape(*shape, 3, 4)

    def test_quaternions_of_every_kind(self):
        special = np.eye(4).tolist() + [[0, HALF, HALF, 0], [HALF, 0, 0, -HALF]]
        q = np.concatenate([self.turns(500, 3), special])
        back = ghoul2.quaternions(ghoul2._rotations(q))
        np.testing.assert_allclose(abs((back * q).sum(1)), 1, atol=1e-12)

    def test_skeleton_file(self):
        parents, frames = [-1, 0, 1, 1, 3], 12
        base, final = self.matrices(5), self.matrices(frames, 5, seed=7)
        made = ghoul2.SkeletonFile.from_final('models/players/probe/probe', list('abcde'), parents, base, final, 0.64)
        data = made.write()
        back = ghoul2.SkeletonFile.read(data)
        self.assertEqual((back.name, back.names, back.parents), (made.name, made.names, parents))
        self.assertEqual(back.write(), data)
        # half a packed step is 1/128 unit an axis, 0.0135 over three axes, and 1/32766 for a turn, which adds 0.006 at
        # the end of an arm of 70 units; these errors must not add up along the bones
        np.testing.assert_allclose(back.final(), final, atol=0.0136)
        np.testing.assert_allclose(back.world(), ghoul2.multiply(final, base[None]), atol=0.02)
        self.assertRaises(FormatError, ghoul2.SkeletonFile.read, data[:-1])

    def test_children_may_stand_before_their_parents(self):
        base, final = self.matrices(3), self.matrices(4, 3, seed=2)
        made = ghoul2.SkeletonFile.from_final('probe', 'abc', [1, 2, -1], base, final)
        np.testing.assert_allclose(ghoul2.SkeletonFile.read(made.write()).final(), final, atol=0.0136)
        made.parents = [1, 0, -1]
        self.assertRaises(FormatError, made.write)

    def test_bones_that_leave_the_range_are_refused(self):
        far = self.matrices(1, 1)
        far[..., 3] = 513
        self.assertRaises(FormatError, ghoul2.pack, far)

    def part(self, vertices, bones, seed=5):
        rng = np.random.default_rng(seed)
        weights = rng.uniform(0.05, 1, (vertices, 4)) * (np.arange(4) <= rng.integers(0, 4, vertices)[:, None])
        ring = np.arange(vertices)
        normals = self.turns(vertices, 9)[:, :3]
        return ghoul2.Part(rng.uniform(-30, 30, (vertices, 3)), normals, rng.uniform(0, 1, (vertices, 2)),
                           (ring[:, None] // 40 + np.arange(4) * 3) % bones, weights / weights.sum(1, keepdims=True),
                           np.stack([ring, (ring + 1) % vertices, (ring + 2) % vertices], 1))

    def test_model_file(self):
        whole = self.part(3000, 60)
        pieces = ghoul2.split(whole)
        self.assertGreater(len(pieces), 3)
        self.assertEqual(sum(len(p.triangles) for p in pieces), 3000)
        corners = np.concatenate([p.places[p.triangles] for p in pieces])
        np.testing.assert_array_equal(corners, whole.places[whole.triangles])
        hand = self.matrices(1)[0]
        surfaces = [ghoul2.Surface('body', 'models/a', [pieces[0]], -1)] + \
            [ghoul2.Surface('body_%d' % i, 'models/a', [p]) for i, p in enumerate(pieces[1:], 2)] + [ghoul2.tag('*r_hand', hand, 7, 1)]
        data = ghoul2.write_glm('models/players/probe/model.glm', 'models/players/probe/probe', 60, surfaces)
        back = ghoul2.ModelFile(data)
        self.assertEqual([s.name for s in back.surfaces], [s.name for s in surfaces])
        for old, new in zip(surfaces, back.surfaces):
            old, new = old.lods[0], new.lods[0]
            np.testing.assert_allclose(new.places, old.places, atol=1e-5)
            np.testing.assert_array_equal(new.triangles, old.triangles)
            dense = [np.zeros((len(p.places), 60)) for p in (old, new)]
            for table, part in zip(dense, (old, new)):
                np.add.at(table, (np.arange(len(part.places))[:, None], part.bones), part.weights)
            np.testing.assert_allclose(dense[1], dense[0], atol=0.004)
        still = np.repeat(np.eye(3, 4)[None], 60, 0)
        np.testing.assert_allclose(ghoul2.bolt_matrix(back.surfaces[-1].lods[0], still), hand, atol=1e-5)

    def test_weld(self):
        part = self.part(10, 5)
        double = ghoul2.Part(*(np.concatenate([a, a]) for a in (part.places, part.normals, part.uvs, part.bones, part.weights)),
                             np.concatenate([part.triangles, part.triangles + 10]))
        joined = ghoul2.weld(double)
        self.assertEqual((len(joined.places), len(joined.triangles)), (10, 20))
        np.testing.assert_array_equal(joined.places[joined.triangles], double.places[double.triangles])


if __name__ == '__main__':
    unittest.main()
