# Expanded melee (`jp_allowExpandedMelee`)

`jp_allowExpandedMelee 1` (server, default 0) adds JA+'s melee grabs. It needs melee grabbing itself to be on
(`g_debugMelee 1`).

## Moves

With the melee weapon (fists), attack + alt attack grabs whoever is in front. The direction held when the
grab lands picks what follows:

| Direction | Move |
|---|---|
| Forward | Punches (stock) |
| Back | Knee and throw down (stock) |
| Right | The third hold (stock) |
| None | The third hold (with `jp_allowExpandedMelee`; otherwise the grab misses) |
| Left | The throw: you hold him up by the collar, and after a moment throw him back over your shoulder (with `jp_allowExpandedMelee`) |

Keep the direction held until the grab lands. Movement stops during the grab, so holding it does not move
you away. A thrown player can break free if he gets away from the hand; the thrower is credited if the
landing kills him.

With `jp_allowSPattacks 1`, alt attack alone with the melee weapon gives the Single Player kicks (double kicks
when flanked, the spin kick when surrounded), as with the staff.
