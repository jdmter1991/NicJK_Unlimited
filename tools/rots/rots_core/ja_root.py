"""The way over the ground of the game's animations, and who takes it in Jedi Academy.

Every clip belongs to one class, found by measuring:

  in place      it stays within a few units
  in the bones  it leaves and comes back: the body does it alone, the player stays where they are
  controller    it ends somewhere else: the frames stand on the spot, rootmotion.cfg holds the way for the game's code
  hybrid        the same, and it leaves the ground: the height of the flight is the controller's as well, crouching and
                tucking stay in the bones

That is what a clip can do. What a move of Jedi Academy does with it stands in ja_moves.json:

  (nothing)     as the class says: the controller makes the way over the ground, the flight stays in the bones
  lifted        the controller makes the flight as well: only where Jedi Academy lifts the player (jumps, flips, leaps)
  physics       Jedi Academy moves the player itself (running, jumping, falling), or the way is too short to be seen
  way: turn     the controller makes the way over the ground, so that walls stop it; the bones turn the body: the dead
  way: home     the bones make the whole way and glide back to their place before the end: he was hit, uses the Force, gets up

So a way is never made twice. Ways are measured from the first frame, in units of Jedi Academy and degrees:
forward, left, up, yaw (to the left).
"""
import numpy as np

from . import coords
from .bnm import TICKS_PER_SECOND

STAYS = 4.0                    # a way shorter than this is none
RETURNS = 24.0                 # a body may lean and step this far from its place and come back
TURNED = 10.0                  # degrees
AIRBORNE = 2.5                 # the lowest point of the body is higher than this: a flight
CLOSE = 0.2, 1.0               # units and degrees that a key may be wrong in rootmotion.cfg
SHOWS = 6.0                    # a stroke that goes no farther keeps its place: Jedi Academy's own feet slide as far
TOUCHES = 0.8                  # a part of the sole that is not higher stands on the floor


def way(pose):
    """[ticks, 4]: forward, left, up, yaw of the character from the first tick on."""
    turn, place = pose.origin[:, :3, :3], coords.points(pose.origin[:, 3, :3])
    yaw = -(pose.heading() - pose.heading()[0])
    start = coords.directions(turn[0, 2][None])[0]                 # where the character looks at first
    left = np.array([-start[1], start[0], 0])
    step = place - place[0]
    return np.stack([step @ start, step @ left, step[:, 2], yaw], 1)


def flight(height, lowest):
    """The part of the height that is a jump: a parabola under every stretch without ground contact, from the height at its
    ends. A clip may end in the middle of a jump or begin there; then the parabola starts from the one end on the ground.
    height: of the hips, lowest: of the lowest point of the body, both [ticks]. -> [ticks]"""
    out, air = np.zeros(len(height)), lowest > AIRBORNE
    edges = np.flatnonzero(np.diff(np.concatenate([[False], air, [False]]).astype(int)))
    for start, end in edges.reshape(-1, 2):
        leaves, lands = start > 0, end < len(height)
        start, end = max(start - 1, 0), min(end, len(height) - 1)
        if end - start < 4:
            continue
        t = np.linspace(0, 1, end - start + 1)
        if leaves != lands:
            t = t if leaves else 1 - t
            curves, base = np.stack([t, t * t], 1), height[start] if leaves else height[end]
        else:
            curves, base = (t * (1 - t))[:, None], height[start] + t * (height[end] - height[start])
        jump = curves @ np.linalg.lstsq(curves, height[start:end + 1] - base, rcond=None)[0]
        out[start:end + 1] = np.clip(jump, 0, np.maximum(lowest[start:end + 1], 0))
    return out


def classify(track, air):
    """'place', 'bones', 'controller' or 'hybrid'"""
    ground = np.linalg.norm(track[:, :2], axis=1)
    if air.max() > 2 * AIRBORNE:
        return 'hybrid'
    if ground.max() < STAYS and abs(track[-1, 3]) < TURNED:
        return 'place'
    if ground[-1] < STAYS and ground.max() < RETURNS and abs(track[-1, 3]) < TURNED:
        return 'bones'
    return 'controller'


def matrices(track):
    """The way as [ticks, 4, 4] row-vector matrices of the game, to put it into the bones."""
    out = np.repeat(np.eye(4)[None], len(track), 0)
    angle = -np.radians(track[:, 3])
    c, s = np.cos(angle), np.sin(angle)
    out[:, 0, 0], out[:, 0, 2], out[:, 2, 0], out[:, 2, 2] = c, -s, s, c
    out[:, 3, 0], out[:, 3, 2], out[:, 3, 1] = -track[:, 1] / coords.SCALE, track[:, 0] / coords.SCALE, track[:, 2] / coords.SCALE
    return out


def from_start(track):
    """A piece of a way, measured from its own first tick."""
    out = track - track[0]
    angle = np.radians(-track[0, 3])
    c, s = np.cos(angle), np.sin(angle)
    out[:, 0], out[:, 1] = c * out[:, 0] - s * out[:, 1], s * out[:, 0] + c * out[:, 1]
    return out


def homeward(track):
    """The way of a body that has to be back where it began at the end: it glides home from its farthest point on."""
    count = len(track)
    turn = min(int(np.linalg.norm(track[:, :2], axis=1).argmax()), count // 2)
    t = np.clip((np.arange(count) - turn) / max(count - 1 - turn, 1), 0, 1)
    return track - (t * t * (3 - 2 * t))[:, None] * track[-1]


def carried(final, track):
    """Frames [ticks, bones, 3, 4] of a body that stands on the spot, taken along a way over the ground."""
    angle, out = np.radians(track[:, 3]), np.array(final, float)
    move = np.zeros((len(track), 1, 3, 3))
    move[:, 0, 0, 0] = move[:, 0, 1, 1] = np.cos(angle)
    move[:, 0, 1, 0], move[:, 0, 0, 1], move[:, 0, 2, 2] = np.sin(angle), -np.sin(angle), 1
    out = move @ out
    out[:, :, 0, 3] += track[:, 1, None]
    out[:, :, 1, 3] -= track[:, 0, None]
    return out


def slip(feet, track=None):
    """How far the worse foot slides on the floor. feet: [ticks, 2, points, 3] of both soles (x to the left, y backwards, the
    floor at 0)    track: the way that the player makes meanwhile, None if he stays"""
    feet = np.array(feet, float)
    if track is not None:
        feet[..., 0] += track[:, 1, None, None]
        feet[..., 1] -= track[:, 0, None, None]
    down = feet[..., 2] < TOUCHES
    step = np.where(down[1:] & down[:-1], np.linalg.norm(np.diff(feet[..., :2], axis=0), axis=-1), np.inf).min(-1)
    return float(np.where(np.isfinite(step), step, 0).sum(0).max())


def keys(track):
    """Numbers of the ticks that are enough to draw the way with straight lines."""
    keep, todo = {0, len(track) - 1}, [(0, len(track) - 1)]
    limit = np.array([CLOSE[0]] * 3 + [CLOSE[1]])
    while todo:
        a, b = todo.pop()
        if b - a < 2:
            continue
        t = np.linspace(0, 1, b - a + 1)[:, None]
        off = (np.abs(track[a:b + 1] - (track[a] + t * (track[b] - track[a]))) / limit).max(1)
        worst = int(off.argmax())
        if off[worst] > 1:
            keep.add(a + worst)
            todo += [(a, a + worst), (a + worst, b)]
    return sorted(keep)


HEAD = """// NicJK: ways that the game's code has to make while an animation of this folder plays (codemp/game/bg_rootmotion.h).
// Ways that are in the bones are not listed, so nothing is moved twice.
//
//   anim NAME SECONDS KEYS [ground] [up] [yaw] [physics] [reach UNITS [HEIGHT]]
//   part forward left up yaw          one line for each key; part 0 is the start of the animation, 1 its end
//
// Units of the game, degrees to the left, measured from the start and the direction of view at the start.
// SECONDS is the length in the original. "physics": nobody makes this way, because Jedi Academy moves the player itself
// while this animation plays (running, jumping), because it is too short to be seen, or because the game holds the pose and
// does not know how far it is. "reach": how far (and how high) Jedi Academy carries the player in this move, for servers with
// g_rootMotion 2. The dead (BOTH_DEATH*) have their way over the ground here; height and turns are in the bones.
rootmotion 1
"""

# The moves of a stroke (wind-up, stroke, transition, return) follow each other here in one flow (ja_blend.py)
JOINED = 'joined\n'

# How far Jedi Academy's own code takes a player with its own animations in the moves in which it moves him itself, from the
# first to the last moment of the animation: measured with its PmoveSingle on a flat floor at 125 frames a second, the jump
# attack and the rolls out of a run. At 30 to 250 frames a second it is up to 5 % more or less.
REACH = {'BOTH_FORCELEAP2_T__B_': (281, 67), 'BOTH_LUNGE2_B__T_': 101, 'BOTH_ROLL_F': 213, 'BOTH_ROLL_B': 260, 'BOTH_ROLL_L': 153, 'BOTH_ROLL_R': 172,
         'BOTH_A1_SPECIAL': 0, 'BOTH_A2_SPECIAL': 192, 'BOTH_A3_SPECIAL': 98}


SPIN = 120                      # degrees


def table(entries, whole=False, spins=()):
    """rootmotion.cfg. entries: [(name, track, parts, physics, note)], parts from 'ground up yaw'.
    whole: the strokes are leaps, which are made with the legs also when he runs    spins: names of single strokes of which that is true"""
    lines = [HEAD, JOINED] + ['whole\n'] * whole + ['whole %s' % name for name in spins]
    for name, track, parts, physics, note in entries:
        picked = keys(track)
        words = parts + (['physics'] if physics else ['reach ' + ' '.join(map(str, np.atleast_1d(REACH[name])))] if name in REACH else [])
        lines.append('anim %s %.3f %d %s\t// %s' % (name, (len(track) - 1) * 2 / TICKS_PER_SECOND, len(picked), ' '.join(words), note))
        lines += ['%.4f %.2f %.2f %.2f %.1f' % ((i / (len(track) - 1),) + tuple(track[i] + 0.0)) for i in picked]
    return '\n'.join(lines) + '\n'


def looks(turns):
    ahead = -turns[:, :, 1]
    angle = np.degrees(np.arctan2(ahead[:, 0], -ahead[:, 1]))
    return np.where(np.hypot(ahead[:, 0], ahead[:, 1]) < 0.3, 0, angle)         # lying down they look up


def spun(angles):
    """Whether the hips turn so far away from the front that no waist can make up for legs that run straight on"""
    return bool(np.abs(angles).max() > SPIN)


def hips(turns):
    """hips.cfg. turns [frames, 3, 3] of the pelvis against its place at rest: where the hips look in every frame, whole degrees to
    the left. The game turns the upper body by the difference when it plays another animation than the legs."""
    numbers = np.rint(looks(turns)).astype(int).astype(str)
    return 'hips 1 %d\n' % len(numbers) + '\n'.join(' '.join(numbers[i:i + 40]) for i in range(0, len(numbers), 40)) + '\n'


def parts_of(track):
    out = []
    if np.linalg.norm(track[:, :2], axis=1).max() >= STAYS:
        out.append('ground')
    if np.abs(track[:, 2]).max() >= AIRBORNE:
        out.append('up')
    if np.abs(track[:, 3]).max() >= TURNED:
        out.append('yaw')
    return out


def side_file(tracks):
    """The complete ways of all clips, tick for tick: [(clip, class, first tick, track)] -> text"""
    lines = ['// complete way of every clip over the ground: tick (60 a second), forward, left, up, yaw, height of a flight']
    for clip, kind, track, air in tracks:
        lines.append('clip %s %s %d' % (clip, kind, len(track)))
        lines += ['%d %.3f %.3f %.3f %.2f %.3f' % ((2 * i,) + tuple(row + 0.0) + (a,)) for i, (row, a) in enumerate(zip(track, air))]
    return '\n'.join(lines) + '\n'
