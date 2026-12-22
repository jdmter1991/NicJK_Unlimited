"""Checks against a real game folder. They run only when ROTS_GAME names it:

  set ROTS_GAME=<folder with default.xbe and pak>
  python -m unittest discover -s tools/rots/tests

ROTS_CACHE may name a folder for the archive index. Nothing is written into the game folder."""
import os
import sys
import unittest

import numpy as np

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))

from rots_core import attach, ban, bnm, coords, ghoul2, msh, native, pak, skeleton, stx, tables          # noqa: E402
from rots_core.game import Game                                                  # noqa: E402

FOLDER = os.environ.get('ROTS_GAME')


@unittest.skipUnless(FOLDER, 'ROTS_GAME is not set')
class GameTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.game = Game(FOLDER, os.environ.get('ROTS_CACHE'))
        cls.bones = bnm.BoneNames(cls.game.text(bnm.BoneNames.PATH))

    @classmethod
    def tearDownClass(cls):
        cls.game.close()

    def body(self, name):
        path = 'meshes\\chars\\%s\\%s' % (name, name)
        model = msh.MeshFile(self.game.read(path + '.msh'), name).models[0]
        return model, skeleton.Skeleton(model.bones)


class Archives(GameTest):
    def test_every_archive_is_complete(self):
        self.assertEqual(self.game.problems, [])
        self.assertEqual(len(self.game.names('animation\\*.bnm', pak.TYPE_ANIMATION)), 2273)
        self.assertEqual(len(self.game.names('*.stx', pak.TYPE_TEXTURE)), 2776)
        self.assertEqual(len(self.bones), 1237)


class Meshes(GameTest):
    def test_every_character_mesh(self):
        """All parse to the last byte (the reader fails on a rest), all indices are in range, the bind pose stands still."""
        count = stubs = 0
        for name in self.game.names('meshes\\chars\\*.msh', pak.TYPE_MESH):
            if self.game.info(name)[3] == pak.SEGMENT:
                continue
            data = self.game.read(name)
            if not msh.is_mesh(data):
                stubs += 1
                continue
            count += 1
            for model in msh.MeshFile(data, name).models:
                bones = skeleton.Skeleton(model.bones) if model.bones else None
                if bones:
                    turns = bones.inverse_bind[:, :3, :3]
                    self.assertLess(abs(np.linalg.det(turns) - 1).max(), 1e-3, name)
                for mesh in model.meshes:
                    for group in mesh.groups:
                        tris = group.triangles()
                        self.assertTrue(np.isfinite(group.positions).all())
                        stored = [p.triangle_count for p in group.prims]
                        if stored and None not in stored:
                            self.assertEqual(sum(stored), len(tris), name)
                        if group.skin and bones:
                            index, weights = group.skin
                            self.assertLess(index.max(), len(bones))
                            self.assertLess(abs(weights.sum(1) - 1).max(), 1e-9)
                            moved = skeleton.skin_vertices(group.positions, index, weights, bones.inverse_bind @ bones.bind)
                            self.assertLess(abs(moved - group.positions).max(), 1e-3, name)
        self.assertGreaterEqual(count, 74)
        print('\n  %d meshes, %d stubs without a mesh' % (count, stubs))

    def test_textures_of_the_bodies(self):
        """Every texture that a playable body names exists and decodes."""
        seen = 0
        for name in ('anakinduel', 'obiduel', 'dooku', 'mace', 'serra', 'cin', 'darthvader', 'obiold', 'grievous', 'yoda'):
            model, _ = self.body(name)
            for mesh in model.meshes:
                for group in mesh.groups:
                    for layer in group.layers:
                        if layer.texture:
                            path = os.path.normpath('meshes\\chars\\%s\\%s.stx' % (name, layer.texture)).replace('/', '\\')
                            self.assertTrue(self.game.has(path), path)
                            texture = stx.Texture(self.game.read(path), path)
                            self.assertEqual(texture.rgba().shape, (texture.height, texture.width, 4))
                            seen += 1
        self.assertGreater(seen, 30)

    def test_attachments(self):
        for kind, read in (('gat', attach.attachments), ('cap', attach.capsules), ('gin', attach.collision_shapes)):
            names = self.game.names('*.xbl_' + kind)
            self.assertTrue(names)
            for name in names:
                read(self.game.read(name), name)
        blade = attach.collision_shapes(self.game.read('meshes\\weapons\\lsaberanakin\\lsaberanakin.xbl_gin'))['capsule'][0][1]
        self.assertTrue(np.allclose(blade, (12.5, 0, 9.5, 0, 0, 34.5, 0), atol=1e-4), blade)


class Animations(GameTest):
    def test_every_animation_decodes(self):
        """All tracks of all animations; quaternions are unit, times rise and stay inside the clip."""
        for name in self.game.names('animation\\*.bnm', pak.TYPE_ANIMATION):
            clip = bnm.Animation(self.game.read(name), name)
            self.assertEqual(self.bones[clip.tracks[0].bone], 'origin', name)
            for track in clip.tracks + list(clip.auxiliary.values()):
                if len(track.rot):
                    self.assertLess(track.rot_t[-1], clip.ticks, name)
                    self.assertLess(abs(np.linalg.norm(track.rot, axis=1) - 1).max(), 0.02, name)

    def test_floor_heights_of_the_original_tools(self):
        """The game stores the height of the lowest bone of many animations. Our skeleton must find the same."""
        keys, errors, bodies = ban.animation_keys(self.game), [], 0
        for name in self.game.names('meshes\\chars\\*.ban'):
            path = name[:-4] + '.msh'
            if not self.game.has(path):
                continue
            binding = ban.BindingFile(self.game.read(name), name)
            wanted = [(r, k) for r, k in zip(binding.records, binding.resolve(keys)) if r and k and r.floor is not None and r.floor]
            if not wanted:
                continue
            bones = skeleton.Skeleton(msh.MeshFile(self.game.read(path), path).models[0].bones)
            bodies += 1
            for record, key in wanted:
                clip = bnm.Animation(self.game.read(key), key)
                pose = skeleton.Pose(bones, clip, self.bones, engine_rules=False)
                errors.append(abs(pose.world[:, :, 3, 1].min() - record.floor))
                if clip.root_mode == skeleton.LOCK_TO_GROUND:           # with the rules the lowest bone touches the floor
                    locked = skeleton.Pose(bones, clip, self.bones, binding=record).world[:, :, 3, 1].min()
                    self.assertLess(abs(locked), 0.2, key)
        errors = np.array(errors)
        print('\n  floor heights: %d in %d bodies, %d within 0.002, %d within 0.02, largest difference %.3f'
              % (len(errors), bodies, (errors < 0.002).sum(), (errors < 0.02).sum(), errors.max()))
        self.assertGreater(len(errors), 700)
        self.assertGreater((errors < 0.02).mean(), 0.98)
        self.assertLess(errors.max(), 0.2)

    def test_partners_stand_where_the_other_half_says(self):
        """A paired move stores where the partner is; the partner's own file must agree."""
        _, bones = self.body('anakin')
        good, pairs = 0, 0
        for name in self.game.names('animation\\grapple\\*_gb.bnm', pak.TYPE_ANIMATION):
            other = name[:-6] + 'gr.bnm'
            if not self.game.has(other):
                continue
            clip, victim = bnm.Animation(self.game.read(name), name), bnm.Animation(self.game.read(other), other)
            ticks = np.arange(0, min(clip.ticks, victim.ticks), 4)
            stored = skeleton.Pose(bones, clip, self.bones, ticks).partner()
            if stored is None:
                continue
            pairs += 1
            real = skeleton.Pose(bones, victim, self.bones, ticks).world[:, 0]
            good += np.median(np.linalg.norm(stored[:, 3, :3] - real[:, 3, :3], axis=1)) < 1.0
        print('\n  %d of %d pairs fit' % (good, pairs))
        self.assertGreater(pairs, 30)
        self.assertGreater(good / pairs, 0.9)


class Native(GameTest):
    CLIPS = ('anakin/anakin_atk_fury_lunge', 'anakin/anakin_nav_jump_in', 'anakin/anakin_intro', 'anakin/anakin_hitre4_vspin',
             'anakin/anakin_altblock2_spinl', 'dooku/dooku_nav_run', 'vader/vader_nav_run', 'yoda/yoda_nav_run',
             'grievous/grievous_nav_run', 'cloak/anakin_altblock2_l_ck', 'serra/serra_nav_run', 'serra/serra_nav_altidle')

    # a test for each rig, so that they can run side by side
    def test_human(self):
        self.compare('rots_rig_human', 45)

    def test_female(self):
        self.compare('rots_rig_female', 4)

    def test_yoda(self):
        self.compare('rots_rig_yoda', 4)

    def test_grievous(self):
        self.compare('rots_rig_grievous', 3)

    def compare(self, rig_name, wanted):
        """Vertices and weapons of the exported files, posed by Jedi Academy's rules, against the original's own skinning."""
        files, keys, checked = {}, ban.animation_keys(self.game), 0
        for rig in [rig for rig in native.RIGS if rig.name == rig_name]:
            native.export(self.game, files.__setitem__, 2, rig.bodies, lambda clip: clip in self.CLIPS, progress=lambda text: None)
            folder = native.PLAYERS + rig.name
            exported = ghoul2.SkeletonFile.read(files['%s/%s.gla' % (folder, rig.name)])
            clips = [line.split() for line in files[folder + '/clips.txt'].decode().splitlines() if line[:2] != '//'][1:]
            for body in rig.bodies:
                model = ghoul2.ModelFile(files[native.PLAYERS + 'rots_%s/model.glm' % body])
                parts = [s.lods[0] for s in model.surfaces if not s.flags]
                tags = {s.name: s.lods[0] for s in model.surfaces if s.flags == ghoul2.BOLT}
                records, (mesh, bones) = native.body_bindings(self.game, body, keys), self.body(body)
                groups = [g for m in mesh.meshes if not m.is_shadow for g in m.groups if len(g.triangles())]
                for name, first, count, ticks in clips:
                    clip = 'animation\\' + name.replace('/', '\\') + '.bnm'
                    if clip not in records or name not in self.CLIPS or name == 'anakin/anakin_intro' and 'anakin' not in body:
                        continue
                    frame = int(count) // 3
                    pose = skeleton.Pose(bones, bnm.Animation(self.game.read(clip), clip), self.bones, [2 * frame], records[clip])
                    skin = bones.inverse_bind @ pose.standing()[0]
                    real = [skeleton.skin_vertices(g.positions[np.unique(g.triangles())], *[x[np.unique(g.triangles())] for x in g.skin], skin)
                            for g in groups]
                    real = coords.points(np.concatenate(real)) - [0, 0, native.FLOOR]
                    final = exported.final(slice(int(first) + frame, int(first) + frame + 1))[0]
                    made = np.concatenate([np.einsum('vk,vkij,vj->vi', p.weights, final[p.bones], np.insert(p.places, 3, 1, 1)) for p in parts])
                    for a, b in ((made[::7], real), (real[::7], made)):
                        far = max(np.sqrt(((a[i:i + 500, None] - b[None]) ** 2).sum(2).min(1)).max() for i in range(0, len(a), 500))
                        # 0.02 nearly everywhere; one cape track of the original is no pure rotation, a .gla cannot hold that
                        self.assertLess(far, 0.1, (body, name))
                    for tag, slot in (('*r_hand', bnm.RIGHT_HAND), ('*l_hand', bnm.LEFT_HAND), ('*l_hand2', bnm.LOWER_LEFT)):
                        weapon = pose.weapon(slot)
                        if weapon is None or tag not in tags or tag == '*l_hand' and len(native.BODIES[body].hilts) == 1:
                            continue
                        there = ghoul2.from_rows(coords.matrices(weapon @ np.linalg.inv(pose.origin)))[0]
                        there[2, 3] -= native.FLOOR
                        here = ghoul2.bolt_matrix(tags[tag], final)
                        self.assertLess(np.abs(here[:, 3] - there[:, 3]).max(), 0.06, (body, name, tag))
                        self.assertLess(np.abs(here[:, :3] - there[:, :3]).max(), 0.01, (body, name, tag))
                    checked += 1
        self.assertGreaterEqual(checked, wanted)


class Tables(GameTest):
    def test_tables(self):
        found = tables.load_all(self.game)
        self.assertEqual({k: len(v) for k, v in found.items()}, {'attack': 30, 'react': 29, 'body': 17})
        row = next(r for r in found['attack']['anakin']['rows'] if r['name'] == 'SFO_Right_Slice')
        self.assertEqual((row['Damage'], row['PowerLvl'], row['Range']), ('20', '1', '0,100'))
        self.assertEqual(sum(len(s['rules']) for s in found['react']['anakin']), 462)


if __name__ == '__main__':
    unittest.main()
