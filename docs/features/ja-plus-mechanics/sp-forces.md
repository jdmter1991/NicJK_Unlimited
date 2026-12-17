# JA+ Force (`jp_allowSPForces` and related settings)

All server settings, off by default (0). The JA+ behaviour was matched against the original game module; no
JA+ code is used.

## `jp_allowSPForces`

**1 - Single Player Force animations.** Force powers play their Single Player animations when you use them
standing still on the ground: Heal (quick, or the full one at level 3), Protect (fast, or full at level 3),
Absorb and Rage (level 2 and up), Mind Trick (two versions by level) and Drain (level 2 and up: its start,
its hold for as long as you drain, and its release). Moving or attacking ends the animation at once.

**2 - also Sith Kiss and Jedi Tornado,** JA+'s two Force grabs, both done with the melee weapon (fists):

| | Sith Kiss | Jedi Tornado |
|---|---|---|
| How | Force Drain (level 2+) on an enemy right in front of you (40 units) | Force Push (level 2+) on an enemy right in front of you (45 units); light side only |
| What happens | You grab him by the throat; both of you are rooted, facing each other, while you keep draining. The drain takes his Force (a half, at level 3 a third, of a normal drain each tick) and costs you less than a normal drain | You spin him round in your grip while he cowers, then throw him off: he is knocked down, takes 15 damage and flies back |
| Ends | You let go, run low on Force, or he gets further than 45 away | When the spin ends, or he gets further than 60 away |
| Escape | His Absorb, at least as strong as your Drain; or, dark side with Push 3, a 12% chance with each push | His Absorb, at least as strong as your Push; or, dark side with Push 3, a 14% chance with each push |

## Other settings

| Setting | What it does |
|---|---|
| `jp_forceCombo 1` | Protect, Absorb and Rage can be on together; Speed with Rage moves 2.21 times as fast (Rage's slowdown afterwards also applies with Speed) |
| `jp_gripSpeedScale <0.4-1.01>` | How fast you move while gripping someone (0: the game's own) |
| `jp_gripOpenSaber 1` / `2` | While you are gripped your saber stays lit (a thrown one is let go of); at 2 it is knocked from your hand when you have less than 35% Force |
| `jp_saberNoForceDrain 1` / `2` | Special saber moves (DFAs, lunges, flips, pull attacks, ...) cost no Force; at 2 katas neither |
| `jp_pushPullKnockDown 1` | Push and Pull work on players who are knocked down |
| `jp_fixAbsorb <scale>` | Absorb gives back the Force spent on Lightning, Drain and Grip by your Absorb level's third times this scale (JA+ used 2.0) |
