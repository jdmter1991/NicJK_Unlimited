# JA+ mechanics in NicJK

NicJK brings back a set of gameplay features that the JA+ mod made popular. They are written for NicJK
(nothing of JA+'s code or assets is used; the behaviour was matched against the original game modules),
and each one is a server setting that is **off by default**. A server turns on only the ones it wants.

Clients predict every feature natively: the setting reaches them in the server info, so movement and
attacks feel the same as on any other move. A NicJK client on an original JA+ server predicts JA+'s
features as before.

| Setting | Feature | Page |
|---|---|---|
| `jp_ledgeGrab 1` | Grab and climb ledges | [ledge-grab.md](ledge-grab.md) |
| `jp_allowSPattacks 1` | Single Player attacks: pull attacks, SP kicks, hilt bash, long leap | [sp-attacks.md](sp-attacks.md) |
| `jp_allowNewDFA 1` | New DFAs, flips and kicks | [new-dfa.md](new-dfa.md) |
| `jp_allowExpandedMelee 1` | Melee grabs: the throw and the third hold | [expanded-melee.md](expanded-melee.md) |
| `jp_allowSPBossMelee 1` | Single Player boss melee: ground slam, spin throw, Kyle's holds | [sp-boss-melee.md](sp-boss-melee.md) |
| `jp_allowSPForces 1`/`2` and others | Single Player Force animations, Sith Kiss, Jedi Tornado, force combos and more | [sp-forces.md](sp-forces.md) |


## Animations

The ledge-grab frames are the Open Jedi Project's (GPL, see `OJP_readme.txt` in the NicJK assets). NicJK's
`_humanoid.gla` is the stock skeleton with those frames appended, so every model on the stock skeleton has
them. Durasteel Studio's SWTOR animation sets carry the same frames by default.
