# How the original combat works, and how NicJK carries it out

Written from the study of the original program and from recordings of it in play. "Tick" is 1/60 second, distances are units of the original
(NicJK shows them times 0.858), health and Force go to 1000. Damage is given as in the original's tables; a duel (Versus) doubles it, and NicJK
always plays by the rules of a duel. How the keys lie is in [PLAYING.md](PLAYING.md), what was tested in [ACCEPTANCE.md](ACCEPTANCE.md).

## The principle

A fighter always plays exactly one **sequence**: an animation with a small program that says, frame by frame, which blade is dangerous, which
other sequence may follow and on which key, where he turns, and what his target may do about it. There are about 1,500 of them. NicJK does not
imitate them with rules of its own: the tool reads them from your copy of the game into `rots.dat`, and an interpreter runs them
(`codemp/game/bg_rots.c`, `bg_rots_script.c`). What the sequences ask for (a hit, a push, a pair) is judged by `bg_rots_rules.c`.

Nothing is decided by chance for a player: no roll whether a blow hits, none whether a block holds.

## Attacks

| | |
|---|---|
| Fast, strong, critical | Each has openers, links and enders. Which one comes depends on the last move, the stick, the distance and whether the target can be finished |
| Combinations | A key counts for a few ticks before the frame at which the running sequence looks for it, so combinations are pressed in rhythm |
| Direction | The stick decides who is meant (nearest in that direction) and in the first frames where the fighter turns; there are own moves to the side and back |
| Range | Comes from the way in the animation itself. The fighter really covers the ground his feet cover (root motion) |
| Charged enders | Keep strong pressed in the last move of a combination: costs 300 Force, breaks a block |
| In the air | Own moves; the strong one can end in a shock wave when he lands |

**Hits** (`Swing_Test` and what follows in `bg_rots_rules.c`): blade, fists and feet are capsules that the sequence switches on for some
frames. One switching on hits each victim once. The attack against the place of the hit, the class and the state of the victim gives reaction,
damage and knock back from the tables of the original (`r_*.csv`, then `b_*.csv`).

**The stick** counts from 40 percent of its way on, and then in every direction it leans to, however little: half pushed, the fighter does the same as
with the stick at the edge. A key is a stick at the edge.

## Defence

| | |
|---|---|
| Block | Hold it. Blows from the front and both sides (270 degrees) do nothing. No stamina, no chip damage |
| What beats it | A blow into the back quarter, charged enders, a few special moves, grabs, power level 5, and a "masterful" attacker |
| Parry | The matching parry is an animation on top of the block: the attack opens a window ("Block1_Left") and the blocker's fitting sequence starts |
| Strafing | With block held the fighter faces his target and walks around it |
| Defensive hop | Block, a direction and jump: 116 to 147 units, can be repeated; also out of a parry |

**Shunts.** An attack opens the window for a shunt while its blade comes. Tap block with the stick forward: **block shunt**, the attacker is turned
aside; then a kick with fast or strong. The victim escapes the kick only by pressing *the same* key as the other one (**counter shunt**); the
wrong one lets him be hit. Tap block with the stick back: **trap shunt**, which has no answer. A shunt is itself a block while it is tried.

**Saber lock.** Press strong while a heavy attack of the other one comes. 60 ticks in the lock, then every 20 ticks who pressed fast or strong
more often pushes the other one; a full way takes 82 ticks, the whole thing 7 seconds at most. The winner has two follow-ups. A separate "clash"
does not exist in the original: two blows at the same time just both count, and what looks like a clash is a parry or a lock. So NicJK has none either.

**Shots.** Who has his blade in the hand and does not attack turns shots from the front away by himself, somewhere. With block held one of five
goes back to who fired it. Raise the block at most 10 ticks before the shot arrives and it always goes back: **perfect deflection**.

## Two bodies

Fighters are round to each other, 20 units each, and nobody moves anybody else: who runs into the other one stops there and slides along him.
Two who stand in each other, as at the end of some moves for two, come apart by themselves as soon as one of them moves, 50 units a second.

## Knock-down, get-up, finishers

A hit of power 4 throws the victim to the ground. He lies for 31 ticks or until he presses something, cannot be hit in the first 12 frames of
getting up, and can attack out of it. Jump at the right moment lands him on his feet. Below 7 percent of his health (Yoda 5) a fighter is **critical**: the
critical attack then becomes a finisher for two, on the ground another one.

## Moves for two

Grabs, grapples, shunts, saber locks and finishers are pairs of animations made for each other. One fighter leads; the other stands where the
leader's animation wants him, to a fraction of a unit. Somebody whom the first blow of a finisher has already killed is held all the same. If one of
them is hit by somebody else or leaves, the pair ends.

Whoever plays his half alone falls out of it on the fifth tick, by a light blow from the front that costs nothing. In the original this is also how
some moves end: the wrong answer to a kick out of a block shunt, or the half of the victim when old Obi-Wan's grapple is over. The count of
ticks is cleared only by a pair that plays together, so somebody who is left alone a second time falls out at once. NicJK adds one exception, because
only here can the dead come back during a finisher: the one who has killed ends his move in peace.

## Force

The meter fills by 31 a second. In a duel push, grip, lightning, stun and saber throw cost 250 each.

| Power | Rule |
|---|---|
| Push | Everybody within 600 units in front, later the farther he stands; damage and way fall with the distance (four steps). A pushed fighter does not hurt the one who pushed him |
| Grip | Keep the push pressed; 200 Force a second; ends with a throw. The victim gets free with eight presses |
| Stun, lightning | Stun: up to five targets, who stand helpless after 1.5 seconds. Lightning: jumps on to a second and a third one, each time with half the strength |
| Saber throw | Up to 720 units, comes back faster; a block stops it from any side |
| Heal | 200 Force a second for 105 health |
| Defence | Holding block opens a defence against all of them, for 10 Force and then 50 a second |

## Rating

Every hit counts for the attacker and against the victim. When the bar over the Force meter is full, the fighter is **masterful** for 20 seconds: no
block stops him. After ten seconds without a hit it falls. `g_rotsRating 0` switches it off.

## Fighters

Ten classes with their own sequences, tables and limits: Anakin, Obi-Wan, old Obi-Wan, Dooku, Mace, Yoda, Grievous (four blades, no Force powers), Vader, Serra
(two blades) and Cin Drallig. Yoda has no parry before the blow arrives in the original either; his block shows only when he is struck. The body is separate from the class: the
file `rots.cfg` of a model names the class (see [FORMATS.md](FORMATS.md)), so ported models fight like any of the ten.

**"Optional" moves.** On the console a level loads only the moves that its own characters use. The others are marked as optional, among them the
moves of a duel: blocks against a lightsaber (`Block2_*`), `BlockShunt_*`, `TrapShunt_*`, `GSO_Launcher_*`. The setting `OptionalMoves` of the PC port
SWROTS-PC loads them everywhere (this is what its documentation says). In NicJK every fighter always has all sequences of his class, so there is no such
setting. Two of Anakin's jumps, `Anakin_Frc_Jump_C1` and `C2`, have no animation on the disc; no rule starts them.

## What NicJK decides itself

These points are not in the original, or are not known for certain:

* **Others.** Damage between a ROTS fighter and a player of another combat system goes through `g_rotsDamageToOthers` and `g_rotsDamageFromOthers`. A JA block
  answers a ROTS blade by JA's rules.
* **Computer opponents.** They play on the same keys as a player. When they press what is NicJK's work; the chances with which they parry, shunt or
  start a lock are the original's.
* **Fists and feet.** In the original a hand or foot has to meet one of the eleven limbs of the victim, and the program only looks while the attacker's
  own place changes. Who stands body against body with his victim therefore grasps nothing: Vader's grapple never holds a standing opponent there
  (15 of 15 recordings), and a kick after a counter shunt can pass beside him. NicJK measures hands and feet against the whole body, as both games do
  with blades. So Vader's grapple works; nearly everywhere else the result is the same.
* **Yoda in a duel.** The original has no duels with Yoda. Its doubled damage of duels does not know his class; in NicJK it holds for him as for everybody.
* **Shots of JA.** Which weapons count as heavy (only the super deflection turns them), and that a super deflection doubles the damage of the shot.
* **Effects.** When and where something is to be seen or heard comes from the original's moves; what it is comes from JA and NicJK: blades,
  trails, sparks, lightning, sounds. The time never slows down, and the view stays your own. `rots_shows` lists what is shown otherwise.
* **Open.** The damage type of shock waves, how much knock back a push gives beside its speed, and the chance with which the original's own opponents
  break free of a grip.
