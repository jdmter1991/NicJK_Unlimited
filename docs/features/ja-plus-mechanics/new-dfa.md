# New DFAs, flips and kicks (`jp_allowNewDFA`)

`jp_allowNewDFA 1` (server, default 0) adds JA+'s extra jump attacks and kicks.

## Moves

| Move | How | Styles |
|---|---|---|
| Close-range jump attack | Forward + jump + attack with someone right in front (100): a short hop into a spin or butterfly instead of the long DFA | strong, dual, staff |
| Flip stab | Forward + jump + alt attack (25 Force) | strong single saber |
| Jump spin kick | Forward + jump + alt attack (25 Force): a hop forward into a kick | staff, or dual sabers in their single-blade stance |
| Flip attack | Forward + jump + alt attack right in front of an enemy (62, 30 Force) | medium single saber, dual |
| Spin kick | Staff: forward + left + alt attack (with `jp_allowSPattacks`) | staff |
| Front-and-back kick | Staff: forward + right + alt attack (with `jp_allowSPattacks`) | staff |

JA+ played these with animations of its own. NicJK uses the closest moves of Jedi Academy's single player
campaign instead, so every model has them: the spin kick, the front-and-back kick, the forward air kick, the
flip slash down and the flip stab down. Kicks knock down whoever they hit.

A NicJK client on an original JA+ server keeps JA+'s own animations there.

## Bots

With the setting on, bots use the forward + jump + alt attack moves of their style when they will land: the
flip stab at close range, the jump spin kick from a little further (60 to 140), the flip attack right in
front, mostly while the enemy is recovering from a swing or otherwise open.
