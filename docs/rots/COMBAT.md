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
frames. One switching on hits each victim once, and a charged blow or a later blow of the same move has its own power and damage. The attack against the place of the hit, the class and the state of the victim gives reaction,
damage and knock back from the tables of the original (`r_*.csv`, then `b_*.csv`).

**The stick** counts from 40 percent of its way on, and then in every direction it leans to, however little: half pushed, the fighter does the same as
with the stick at the edge. A key is a stick at the edge. The direction of the stick against the body counts from the heading that the body has after the
turn of the same tick.

**The target** goes from one move to the next only when the new blow really reaches him. A move out of range, or one that is no blow (most dodges), starts
without a target: the fighter turns to the stick for that tick and looks for a target again in the next one.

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
does not exist in the original: two blows at the same time just both count, and what looks like a clash is a parry or a lock. So NicJK has no rule for it either; it shows Jedi Academy's clash (sparks, flare, sound) where a blow meets the blade of somebody who does not block, and again and again where locked sabers do.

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
| Push | Everybody within 600 units in front, later the farther he stands; damage and way fall with the distance (four steps). A pushed fighter does not hurt the one who pushed him. Who raises his block after the push has been sent can still hold it off. Yoda's push is a ball that flies 450 units a second and has reactions of its own |
| Grip | Keep the push pressed; 200 Force a second. Somebody has to stand within 90 degrees of the front. He is lifted by 36 units; the end is a throw 360 units far (Grievous flies 180). The victim gets free with eight presses |
| Stun, lightning | Stun: up to five targets, who stand helpless after 1.5 seconds; when all of them are stunned it ends by itself. Lightning: jumps on to a second and a third one, each time with half the strength |
| Saber throw | Up to 720 units, comes back faster; the target has to be within 120 degrees of the front; a block stops it from any side |
| Heal | 200 Force a second for 105 health |
| Defence | Holding block opens a defence against all of them, for 10 Force and then 50 a second |

## Rating

Every hit counts for the attacker and against the victim. When the bar over the Force meter is full, the fighter is **masterful** for 20 seconds: no
block stops him. After ten seconds without a hit it falls. `g_rotsRating 0` switches it off.

## Fighters

Ten classes with their own sequences, tables and limits: Anakin, Obi-Wan, old Obi-Wan, Dooku, Mace, Yoda, Grievous (four blades, no Force powers; his meter pays for the blaster, 200 a shot or 300 charged, for the charge, 200 a second, and for four arms, 120 a second), Vader, Serra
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
* **Several against one.** Around everybody are four quarters. A computer fighter takes one before he attacks and walks into it; at most four work on
  one target at a time (two for the Jedi Brute, one for Grievous), the others wait about 200 units away and try again every half second. Who is
  closer than the farthest attacker takes his place. This is the rule of the original (0x17E8A0, 0x186A20). NicJK's own: whose target has
  no place left prefers another opponent, since a server has more fighters than the original, and he goes round the target to a quarter behind it.
  Players are never held back. `rots groups` shows who attacks whom.
* **Computer opponents.** They play on the same keys as a player. When they press what is NicJK's work; the chances with which they parry, shunt or
  start a lock are the original's.
* **Fists and feet.** In the original a hand or foot has to meet one of the eleven limbs of the victim, and the program only looks while the attacker's
  own place changes. Who stands body against body with his victim therefore grasps nothing: Vader's grapple never holds a standing opponent there
  (15 of 15 recordings), and a kick after a counter shunt can pass beside him. NicJK measures hands and feet against the whole body, as both games do
  with blades. So Vader's grapple works; nearly everywhere else the result is the same.
* **Yoda in a duel.** The original has no duels with Yoda. Its doubled damage of duels does not know his class; in NicJK it holds for him as for everybody.
* **Grievous' blaster.** The bolts leave the muzzle of the gun, about 50 units in front of him, and take 40, charged 120, in a duel. In the original the first
  light bolt misses somebody who stands 300 units away and the second or third hits; in NicJK the first one hits. Why is not known.
* **A leash.** The original never lets the two fighters of a duel get further than about 445 units from each other. NicJK does not hold anybody back.
* **Two bodies in a move for two.** The original draws the victim to his place with a physical joint, so he sways for some ticks. NicJK puts him there at once.
* **Shots of JA.** Which weapons count as heavy (only the super deflection turns them), and that a super deflection doubles the damage of the shot.
* **Effects.** When and where something is to be seen or heard comes from the original's moves; what it is comes from JA and NicJK: blades,
  trails, sparks, lightning, sounds. The shield of the Force defence is the blue shell of Absorb, that of the super deflection the green one of
  Protect. Without enough Force the hand glows for a moment, and your own Force bar flashes. The time never slows down, and the view stays
  your own. Also left out: the shake of the pad, eyes that close, trails behind feet, limbs that a finishing move cuts off, the small flashes
  between two locked sabers, the servos of Grievous. `rots_shows` lists every order and what becomes of it.
* **Open.** The damage type of shock waves, how much knock back a push gives beside its speed, and the chance with which the original's own opponents
  break free of a grip.

## The fighters whom only the computer plays in the original

Two Jedi Knights (`rots_jdknight_a`, `rots_jdknight_b`), the Padawan (`rots_padwfem`), the Sentinel (`rots_jdsniper`) and the Brute with his
double-bladed lightsaber (`rots_jdbrute_b`), and the MagnaGuard with his electrostaff (`rots_grievbguard`) can be chosen like the others. Bodies, animations, attacks, combinations, damage and reactions are
theirs from the original. The Knight and the Brute also break out with an attack of their own after blocking too much (two blocks in quick succession). Different from the original:

* **Health and Force are 1000**, as those of the other fighters. In the original the Jedi have 65 (Padawan), 100, 120 and 220 (Brute) and fall after a few hits.
* They were not recorded in the original, so nothing here has been compared with it while it runs.
* They have fewer moves than the heroes: one or two combinations each and no charged attacks.
* The Sentinel has no strong attack from the guard: the original has a lunge for him that nothing in its program ever starts.
* The Brute's two blades count as one long one from tip to tip.
* The MagnaGuard's staff glows at its ends with two short purple blades of Jedi Academy. He has 1000 health in the original too when a
  player leads him, and no Force powers. Left out: climbing walls and ceilings, and the attacks that two guards do together.
* The menu of the original has no picture of them; theirs are drawn from the models.

## Three fighters made from those of the original

`AnakinDark` is Anakin as he is from the tenth mission of the story on: lightning instead of stun, all other moves are the same. The program of the
original contains both; its duels, and so the recordings, have only the stun.

`CinDralligDark` and `Chancellor` are made by NicJK from moves of the original (`tools/rots/rots_core/xbe/variants.py`); no recording of the
original can confirm them. `CinDralligDark` is Cin Drallig with lightning in place of stun. The Chancellor (`rots_palpatine_grey`) fights the
same way, and his charged fast attack while he moves forward is Anakin's leap with a turn;
standing he has the quick strikes. Where Cin Drallig's standing combos end with a turn on the knee (fast, fast, strong and strong, fast,
strong), his end with Dooku's turn with the back to the enemy. His three standing strong strokes are Anakin's delayed smash, Anakin's
left spin slice and Dooku's right spin, with the damage they have there; the first is also his attack out of a guard, after a Force pull
and from the ground. The combos and the charged strong attack are still Cin Drallig's. He stands as Anakin does and guards himself as Mace Windu does, with the blade level beside the shoulder. His lightsaber is his own,
`rots_chancellor_red`: the hilt of the saber pack `saber_sidious_hd` (hero version) if `rots.py hilts` was given that pack, else Anakin's. The game has a body and a class for Palpatine, but that class cannot attack.
