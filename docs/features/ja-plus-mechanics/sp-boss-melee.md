# Single Player boss melee (`jp_allowSPBossMelee`)

`jp_allowSPBossMelee 1` (server, default 0) gives players three melee attacks of Jedi Academy's single player
bosses. Clients predict them from the server info. Nothing changes while it is 0.

## Moves

| Move | How | Origin |
|---|---|---|
| Ground slam | Crouch + alt attack, no direction, on the ground with the saber at rest (50 Force). Any saber. | Tavion's scepter slam |
| Spin throw | Dual sabers in the dual style: crouch + alt attack + back (50 Force) | Alora's spin throw |
| Grab holds with the Single Player timing | Fists, attack + alt attack (needs `g_debugMelee 1`), as before | Boss Kyle's grab and grapple |

**Ground slam.** A 2.75 second move; you are rooted for all of it. About 1.55 seconds in, the blow lands in
front of you: everyone within 300 units is thrown out (harder the closer) and knocked down if on the ground,
and those within 150 take 20 to 30 damage. Teammates are not affected. Uses the Single Player slam effects and
sounds.

**Spin throw.** A rooted spin with both blades out (2.55 seconds) that hits everyone around you, each hit
doing a quarter of a normal swing, as Alora's spin slash. In Single Player this animation had no attack of its
own; this is NicJK's.

**Grab holds.** The three holds land their hits at the moments the Single Player boss did, with its damage:
the punches (forward) end by throwing the victim back and knocking him down, the knee and throw (back) has four
blows, and the third hold (strafe, or no direction with `jp_allowExpandedMelee`), which does no damage in
stock multiplayer, has three blows and ends by throwing the victim off.

## Bots

Bots use the slam when two or more enemies are close (or one close enemy is open), and dual saber users the
spin throw when enemies are right around them, with a long gap between uses.

## Survey of the Single Player bosses' melee (for reference)

Taken from the Single Player game code (OpenJK, GPL):

- Kyle (boss): grab and three paired holds (`BOTH_KYLE_GRAB`, `BOTH_KYLE_PA_1-3` with `BOTH_PLAYER_PA_1-3`,
  `BOTH_PLAYER_PA_3_FLY`). Multiplayer already had the holds; their Single Player timing is above.
- Tavion: the scepter ground slam (`BOTH_TAVION_SCEPTERGROUND`), above. Her scepter beam is a ranged attack and
  her sword power a recharge, so neither is used.
- Alora: the spin throw (`BOTH_ALORA_SPIN_THROW`) has no attack code in Single Player; NicJK's is above. Her spin
  slash is already a multiplayer saber move.
- Desann, Luke, Rosh, Reborn, Shadowtroopers: their melee is the generic saber kicks (already in multiplayer,
  and with `jp_allowSPattacks`), plus the Force Drain grab, which belongs to the JA+ Force moves.
- Tuskens and Noghri: staff strikes made for holding a staff; not used.
- Boba Fett, Galak, Rax, the Kothos twins: no melee of their own.
- Creatures (rancor, wampa, howler): other skeletons, not usable by players.
