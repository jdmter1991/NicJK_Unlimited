"""The weights of a ported model: from the bones of Jedi Academy to those of the game.

Most bones have one partner. Where the game has more joints than Jedi Academy (waist, forearm, foot) two bones share the
weight of one, depending on the place; the borders were read off the original characters."""
import numpy as np

from .port_fit import FORWARD, MOST_WEIGHTS, SIDES, gather, smooth

# part: first bone, second bone, where the second one begins and where it has everything.
# The trunk is measured from the hips (0) to the neck (1), a forearm from the elbow to the wrist.
TRUNK = {'pelvis': ('root_pelvis_g', 'root_g', 0.12, 0.31), 'lower_lumbar': ('root_g', 'spine1_g', 0.29, 0.52),
         'upper_lumbar': ('spine2_g', 'spine3_g', 0.55, 0.72)}
FOREARM = 0.12, 0.70
TOES = -0.10, 0.34             # before and behind the joint of the toes, in lengths of the foot from the ankle to it
SAME_PLACE = 0.01              # vertices closer than this are one point of the model
SMALL_WEIGHT = 0.02
HAND = 0.07, 0.165             # a hand begins nearer to the wrist than this and does not reach further, in heights of the head
UNLIKE = 0.8                   # but with weights further apart than this (0 to 2) they belong to things that only touch


class Shares:
    """lines: the mapping; posed: the skeleton in the pose of the model (port_fit.Posed)."""

    def __init__(self, target, posed, lines):
        self.target, self.posed, self.lines = target, posed, lines
        sure = {line.part for line in lines if line.confidence > 0.5}
        self.has_twist = {s: s + 'radiusX' in sure for s in SIDES}
        self.has_toes = {s: s + 'tarsal' in sure for s in SIDES}

    def of(self, bone, points):
        """(numbers of bones, shares [n, bones]) of one source bone at points [n, 3] of the posed skeleton."""
        line, target = self.lines[bone], self.target
        whole = np.ones((len(points), 1))
        if line.to:
            return [target.number[line.to]], whole
        part = line.part or 'pelvis'
        side, limb = (part[0], part[1:]) if target.table.side[part] else ('', part)
        if part in TRUNK:
            first, second, low, high = TRUNK[part]
            a, b = self.posed.hips(), self.posed.neck()
            return self._two(first, second, smooth(((points - a) @ (b - a) / ((b - a) @ (b - a)) - low) / (high - low)))
        if limb == 'radius' and not self.has_twist[side] and side + 'hand' in self.posed.joint:
            a, b = self.posed.joint[side + 'radius'], self.posed.joint[side + 'hand']
            t = (points - a) @ (b - a) / ((b - a) @ (b - a))
            return self._two('elbow_%s_g' % side.upper(), 'forearmTwist_%s_g' % side.upper(), smooth((t - FOREARM[0]) / (FOREARM[1] - FOREARM[0])))
        if limb == 'talus' and not self.has_toes[side]:
            return self._foot(side, points)
        return [target.of_part(part)], whole

    def _two(self, first, second, t):
        one, two = self.target.bone(first), self.target.bone(second)
        if one is None or two is None:
            return [one if two is None else two], np.ones((len(t), 1))
        return [one, two], np.stack([1 - t, t], 1)

    def _foot(self, side, points):
        ankle, toe = self.target.bone('ankle_%s_g' % side.upper()), self.target.bone('toe_%s_g' % side.upper(), 'toe_01_%s_g' % side.upper())
        if toe is None:
            return [ankle], np.ones((len(points), 1))
        place = lambda i: self.posed.moves[i, :, :3] @ self.target.base[i][:, 3] + self.posed.moves[i, :, 3]
        length = float((place(toe) - place(ankle)) @ FORWARD)
        ahead = (points - place(toe)) @ FORWARD / max(length, 1e-3)
        t = smooth((ahead - TOES[0]) / (TOES[1] - TOES[0]))
        return [ankle, toe], np.stack([1 - t, t], 1)

    def weights(self, points, bones, weights):
        """-> bones [n, 4], weights [n, 4], the share of each vertex that was cut off."""
        out_bones, out_weights = [], []
        for column in range(bones.shape[1]):
            number, share = np.zeros((len(points), 2), int), np.zeros((len(points), 2))
            for bone in np.unique(bones[weights[:, column] > 0, column]).tolist():
                chosen = np.flatnonzero((bones[:, column] == bone) & (weights[:, column] > 0))
                numbers, shares = self.of(bone, points[chosen])
                number[chosen[:, None], np.arange(len(numbers))] = numbers
                share[chosen[:, None], np.arange(len(numbers))] = shares * weights[chosen, column, None]
            out_bones.append(number)
            out_weights.append(share)
        return gather(np.concatenate(out_bones, 1), np.concatenate(out_weights, 1))


def strays(places, triangles, on_hand, wrist, height):
    """Vertices of a robe that hang on a hand by mistake, as exporters that go by the nearest bone leave them.

    on_hand [n]: the weight on one hand and its fingers. A bunch of such vertices is a stray one if it begins well away from the
    wrist, reaches further than a hand and is part of something that is no hand. A purse in the hand is not.
    -> [(vertex, the nearest one of the same piece of mesh that is in order)]"""
    held, away = on_hand > SMALL_WEIGHT, np.linalg.norm(places - wrist, axis=1) / height
    if not (held & (away > HAND[1])).any():
        return []
    groups, edges = same_points(places), np.concatenate([triangles[:, [0, 1]], triangles[:, [1, 2]]])
    piece, bunch, out = _pieces(groups, edges), _pieces(groups, edges[held[edges].all(1)]), []
    for number in np.unique(bunch[held & (away > HAND[1])]).tolist():
        inside = held & (bunch == number)
        whole = piece == piece[np.flatnonzero(inside)[0]]
        good = np.flatnonzero(whole & ~held)
        if away[inside].min() < HAND[0] or held[whole].mean() > 0.5:
            continue
        for vertex in np.flatnonzero(inside).tolist():
            out.append((vertex, int(good[((places[good] - places[vertex]) ** 2).sum(1).argmin()])))
    return out


def _pieces(groups, edges):
    """The number of the connected piece of mesh for each vertex. groups: vertices on one point have the same number."""
    label, ends = np.arange(groups.max() + 1), groups[edges]
    while True:
        lowest, new = label[ends].min(1), label.copy()
        np.minimum.at(new, ends[:, 0], lowest)
        np.minimum.at(new, ends[:, 1], lowest)
        if (new == label).all():
            return label[groups]
        label = new[new]


def same_points(places, step=SAME_PLACE):
    """The number of the point for each vertex. Two that a border of the grid separates are still found as one."""
    groups = np.arange(len(places))
    for offset in (0.0, 0.5):
        _, index = np.unique(np.floor(places / step + offset), axis=0, return_inverse=True)
        index = index.reshape(-1)
        lowest = np.full(index.max() + 1, len(places))
        np.minimum.at(lowest, index, groups)
        groups = np.minimum(groups, lowest[index])
    while (groups[groups] != groups).any():
        groups = groups[groups]
    return np.unique(groups, return_inverse=True)[1].reshape(-1)


def join_seams(points, bones, weights, count, seen):
    """Vertices on one point get the same weights, so that no gap opens between two surfaces. count: bones of the skeleton.

    seen [n]: False for the lids that show only where a limb was cut off. They do not take part, but follow the surface they
    close. Weights that are too unlike stay apart (the two sides of a mouth). Returns bones, weights, vertices changed."""
    groups = same_points(points)
    shared = np.flatnonzero(np.bincount(groups)[groups] > 1)
    if not len(shared):
        return bones, weights, 0
    full = np.zeros((len(shared), count), np.float32)
    for k in range(bones.shape[1]):
        full[np.arange(len(shared)), bones[shared, k]] += weights[shared, k]
    group, visible = np.unique(groups[shared], return_inverse=True)[1].reshape(-1), seen[shared]
    new, left = full.copy(), visible.copy()
    while left.any():                                     # in each round one bunch of similar vertices of every point
        first = np.full(group.max() + 1, -1)
        first[group[left][::-1]] = np.flatnonzero(left)[::-1]
        bunch = left & (first[group] >= 0)
        bunch[bunch] = np.abs(full[bunch] - full[first[group[bunch]]]).sum(1) <= UNLIKE
        mean = np.zeros((len(first), count), np.float32)
        np.add.at(mean, group[bunch], full[bunch])
        mean /= np.maximum(np.bincount(group[bunch], minlength=len(first)), 1)[:, None]
        new[bunch] = mean[group[bunch]]
        left &= ~bunch
    _follow(full, new, group, visible)
    change = np.abs(new - full).sum(1) > 1e-4
    top = np.argsort(-new[change], axis=1, kind='stable')[:, :MOST_WEIGHTS]
    bones, weights = bones.copy(), weights.copy()
    bones[shared[change]], weights[shared[change]], _ = gather(top, np.take_along_axis(new[change], top, 1))
    return bones, weights, int(change.sum())


def _follow(full, new, group, visible):
    """A lid takes the new weights of the visible vertex on its point whose old weights were like its own."""
    members = {}
    for i in np.flatnonzero(visible).tolist():
        members.setdefault(int(group[i]), []).append(i)
    for i in np.flatnonzero(~visible).tolist():
        near = members.get(int(group[i]))
        if near:
            gap = np.abs(full[near] - full[i]).sum(1)
            if gap.min() <= UNLIKE:
                new[i] = new[near[int(gap.argmin())]]
