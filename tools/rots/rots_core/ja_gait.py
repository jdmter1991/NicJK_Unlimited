"""Plant and time cues on the packed JA feet of a converted locomotion loop.

Animation events are keyed by absolute GLA frame and event type in
BG_ParseAnimationEvtBlock. A backward alias sharing a frame range plays
these exact events, in reverse order. Store the same physical placements.
"""
import numpy as np

from . import ghoul2, ja_floor, ja_rest
from .native import FLOOR


def feet(file, pose):
    """Minimum height at heel and ball, in JA units for a stock-jointed rig."""
    out = []
    for side in "lr":
        n = file.names.index(side + "talus")
        foot = pose[:, n]
        up = ja_rest.unit(np.array(ja_rest.SOLE_UP) * [1 if side == "r" else -1, 1, 1])
        turn = ja_rest.shortest_turn([0, 0, 1], up)
        offsets = np.array([[0, 1.8, -ja_rest.ANKLE_HEIGHT],
                            [0, -4.7, -ja_rest.ANKLE_HEIGHT]])
        points = file.base[n, :, 3] + offsets @ turn.T
        out.append((foot[:, 2, :3] @ points.T).min(1) + foot[:, 2, 3] + FLOOR)
    return np.array(out)


def contacts(low):
    """One planted frame per support phase, including a phase across frame 0.

    For each alternating support interval, look for a low sole while the
    opposite foot is lifted. An interval crossing the loop boundary is one
    step. A flat idle, airborne interval or unreadable motion has no cues.
    """
    if low.ndim != 2 or low.shape[0] != 2 or not np.isfinite(low).all():
        raise ValueError("Expected finite left and right foot samples")
    if low.shape[1] < 2:
        return []
    support = np.argmin(low, axis=0)
    active = np.flatnonzero((low.min(axis=0) <= ja_floor.HANGS) &
                            (np.abs(low[0] - low[1]) >= ja_floor.HANGS))
    if len(np.unique(support[active])) < 2:
        # Some shuffles have little clearance, or different biases under
        # each retargeted foot. Keep the absolute ground check, then use
        # lift relative to each sole's own low pose to disambiguate.
        if np.any(np.ptp(low, axis=1) < ja_floor.STANDS):
            return []
        raised = low - low.min(axis=1, keepdims=True)
        frames = np.arange(low.shape[1])
        valid = ((low[support, frames] <= ja_floor.HANGS) &
                 (np.abs(low[0] - low[1]) >= ja_floor.STANDS))
        active = np.flatnonzero(valid)
        if len(np.unique(support[active])) < 2:
            # When the soles never pass each other, require the supporting
            # foot below mid-swing and the other above, with a low plant.
            fraction = raised / np.ptp(low, axis=1, keepdims=True)
            side = np.argmin(fraction, axis=0)
            down = ((raised[side, frames] <= ja_floor.STANDS) &
                    (low[side, frames] <= ja_floor.HANGS))
            valid = down & (fraction[side, frames] < .5) & (fraction[1 - side, frames] >= .5)
            if len(np.unique(side[valid])) < 2:
                return []
            support, active = side, np.flatnonzero(valid)
    previous = np.roll(support[active], 1)
    change = np.flatnonzero(support[active] != previous)
    if len(change) < 2:
        return []
    steps = []
    for i, first in enumerate(change):
        last = change[(i + 1) % len(change)]
        section = active[np.arange(first, last if last > first else last + len(active)) % len(active)]
        side = support[section[0]]
        sole = low[side, section]
        # Favor a low frame near the middle of a flat plant so that both
        # playback directions sound during contact, even on a reversed alias.
        stable = section[sole <= sole.min() + ja_floor.STANDS]
        frame = stable[(len(stable) - 1) // 2]
        steps.append((int(frame), "lr"[side]))
    return sorted(steps)


def high_leap(low):
    """Both soles rise past the JA player origin, unlike a running stride."""
    return np.max(np.min(low, axis=0)) > FLOOR


def center_walk(fighter, clip):
    """Remove only a persistent vertical bias, never the rise of each step."""
    low = ja_floor.soles(fighter, clip.final)
    if low.max() >= 0.0 or low.min() >= -ja_floor.HANGS:
        return 0.0
    lift = -float(np.median(low))
    clip.final = ja_floor.raised(clip.final, lift)
    clip.frames = ghoul2.pack_frames(fighter.humanoid.parents, clip.final)
    clip.final = fighter.unpacked(clip.frames)
    return lift
