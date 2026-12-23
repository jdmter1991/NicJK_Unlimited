"""Finds the piece of the game's animations that moves the blade as a move of Jedi Academy does.

Jedi Academy decides a hit with the blade itself, and the name of a swing says from where to where it goes. So a swing is
chosen by the way of its tip, not by its name: the tip is followed over the length of the move and compared with the tip
of the stock animation at the same part of the time.

A path is [frames, 12]: hilt and direction of the right blade, then of the left one; forward, left, up from the feet.
"""
import numpy as np

from . import ghoul2
from .native import FLOOR

BLADE = 40.0                   # length of a blade, for the way of its tip
POINTS = 9                     # the ways are compared at so many moments
FRAMES_PER_SECOND = 30


def path(fighter, final):
    out = []
    for side in 'rl':
        weapon = ghoul2.multiply(final[:, fighter.humanoid.number[side + 'hang_tag_bone']], fighter.hilts[side][None])
        for v in (weapon[..., 3] + [0, 0, FLOOR], weapon[..., 2]):
            out += [-v[:, 1], v[:, 0], v[:, 2]]
    return np.stack(out, 1)


def tip(blades, hand=0, length=BLADE):
    at = 6 * hand
    return blades[:, at:at + 3] + length * blades[:, at + 3:at + 6]


def sampled(values, start, count):
    """The rows from start on, count frames long, at POINTS moments. start may be an array: [starts, POINTS, columns]"""
    at = np.asarray(start)[..., None] + np.linspace(0, count - 1, POINTS)
    low = np.minimum(at.astype(int), len(values) - 1)
    part = (at - low)[..., None]
    return values[low] * (1 - part) + values[np.minimum(low + 1, len(values) - 1)] * part


def direction(tips):
    """Degrees of the strike as the fighter sees it (0 to his left, 90 up, -90 down), where the tip is in front of him."""
    front = tips[..., 0] > 0.35 * tips[..., 0].max(-1, keepdims=True)
    first = front.argmax(-1)
    last = tips.shape[-2] - 1 - front[..., ::-1].argmax(-1)
    rows = np.arange(len(tips))
    step = tips[rows, last] - tips[rows, first]
    return np.degrees(np.arctan2(step[:, 2], step[:, 1])), np.linalg.norm(step[:, 1:], axis=1)


class Found:
    """clip, first, count (frames), away (units, mean distance of the tips), turned (degrees between the strikes),
    seconds, cost"""

    def __init__(self, clip, first, count, away, turned, cost):
        self.clip, self.first, self.count, self.away, self.turned, self.cost = clip, first, count, away, turned, cost

    @property
    def seconds(self):
        return (self.count - 1) / FRAMES_PER_SECOND


def search(stock, seconds, clips, hands=(0,), length=BLADE, slowest=2.2, quickest=0.6, most_turned=40.0, strike=True, prefer=None):
    """The best piece of every clip, best first. stock: the path of the move, seconds: how long it lasts.
    clips: {name: path}. strike=False leaves the direction out, for poses and returns.
    prefer(clip, first, last): factors on the cost of the pieces from the frames first to last, arrays"""
    goal = [sampled(tip(stock, hand, length), 0, len(stock)) for hand in hands]
    goal_way, _ = direction(goal[0][None])
    out = []
    for name, blades in clips.items():
        best = None
        tips = [tip(blades, hand, length) for hand in hands]
        shortest = max(int(np.ceil(seconds * quickest * FRAMES_PER_SECOND)) + 1, 4)
        for count in range(shortest, min(max(int(seconds * slowest * FRAMES_PER_SECOND) + 1, shortest + 1), len(blades)) + 1):
            starts = np.arange(len(blades) - count + 1)
            ours = [sampled(t, starts, count) for t in tips]
            away = np.mean([np.linalg.norm(o - g, axis=2).mean(1) for o, g in zip(ours, goal)], 0)
            cost = away * (1 + 0.25 * abs(np.log((count - 1) / FRAMES_PER_SECOND / seconds)))
            if prefer:
                cost = cost * prefer(name, starts, starts + count - 1)
            turned = np.zeros(len(starts))
            if strike:
                way, size = direction(ours[0])
                turned = np.abs((way - goal_way + 180) % 360 - 180)
                cost = cost * (1 + turned / 90) + np.where((turned > most_turned) | (size < 0.5 * length), 1e3, 0)
            pick = int(cost.argmin())
            if best is None or cost[pick] < best.cost:
                best = Found(name, int(starts[pick]), count, float(away[pick]), float(turned[pick]), float(cost[pick]))
        if best is not None and best.cost < 1e3:
            out.append(best)
    return sorted(out, key=lambda found: found.cost)
