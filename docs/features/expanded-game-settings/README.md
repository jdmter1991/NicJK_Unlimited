# Expanded game settings

NicJK's expanded game settings: gameplay additions a server can turn on one by one. Each is a server setting,
**off by default**, and all of them can be set in the game's host menu under Advanced > NicJK Expanded Options
(the Expanded Game Settings section) or from the console.

Clients predict every movement and attack addition: the settings reach them in the server info, packed into one
key (`njkx`, written by `G_UpdateExpandedInfo` from the game's own values) so they cannot push the 1024-character
server info over its limit. The moves feel the same as any other.

| Setting | Adds | Page |
|---|---|---|
| `g_ledgeGrab 1` | Grab and climb ledges | [ledge-grab.md](ledge-grab.md) |
| `g_spAttacks 1` | Single Player attacks: pull attacks, SP kicks, hilt bash, long leap | [sp-attacks.md](sp-attacks.md) |
| `g_acrobaticAttacks 1` | Close-range jump attacks, flips and extra staff kicks | [acrobatic-attacks.md](acrobatic-attacks.md) |
| `g_expandedMelee 1` | Melee grabs: the throw and the third hold | [expanded-melee.md](expanded-melee.md) |
| `g_bossMelee 1` | Single Player boss melee: ground slam, spin throw, Kyle's holds | [sp-boss-melee.md](sp-boss-melee.md) |
| `g_spForces 1`/`2` and others | Single Player Force animations, Sith Kiss, Jedi Tornado, force combos and more | [sp-forces.md](sp-forces.md) |

Bots use the moves of every setting that is on.

## Animations

The ledge-grab frames are the Open Jedi Project's (GPL, see `OJP_readme.txt` in the NicJK assets). NicJK's
`_humanoid.gla` is the stock skeleton with those frames appended, so every model on the stock skeleton has
them. Durasteel Studio's SWTOR animation sets carry the same frames by default. The other moves use animations
every Jedi Academy humanoid already has.
