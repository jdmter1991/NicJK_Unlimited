# Combat acceptance table for the Revenge of the Sith fighters

Every part of the original's combat, with what was really seen of it. There are four words: **PASS** was tested and is right, **FAIL** was
tested and has the fault that is named, **BLOCKED** cannot be tested here for the reason that is named, **NOT RUN** was not tested.

**In the game** is NicJK itself: the scenes named in the last column were played at 1280x720 and at 1920x1080 on `mp/duel1`,
two fighters with fixed keys. `tests/rots/scenes.py` plays most of them anew. PASS: the game's own table (`rots log`) shows these moves and this damage at both sizes, everything
at the same tick as in the test program (3 ticks apart at most), and both fighters in the same places (2 units and 5 degrees at most).

**Original** lays recordings of the original program beside our rules (`tests/rots/replay.py`): the same keys at the same ticks. A recording is the
same when both fighters play the same moves with the same frames and have the same health at every tick; for attacks to the side,
strafing, hops and root motion place and direction count instead of the health. PASS: all recordings of the line are the same. One that parts from
ours in a single tick makes a FAIL; the numbers say how many do. What differs, and why, is listed under the table.

A FAIL is strict on both sides. In the game it is given as soon as one scene is out of place by more than 2 units, even when all moves and
all damage are right; the last column says by how much. In the column "Original" the second number counts recordings with the same moves
and the same damage, 3 ticks apart at most.

| # | Mechanic | In the game | Original | Evidence |
|---|---|---|---|---|
| 1 | Fast attacks | PASS | FAIL: 33 of 38 recordings the same; the same moves and damage in 38 of 38 | scene fast4; `SFO_Right_Slice_DS`, `SFL_Vertical_Chop` |
| 2 | Strong attacks | PASS | FAIL: 34 of 40 recordings the same; the same moves and damage in 40 of 40 | scene strong; `SSO_Delayed_Smash`, `SSL_Left_Spin_Slice` |
| 3 | Critical strikes | FAIL | FAIL: 26 of 31 recordings the same; the same moves and damage in 31 of 31 | scene critical; `Anakin_Kill_Lunge`; critical: 2.1 units and 0 degrees apart at tick 53 (`Anakin_Kill_Lunge`) |
| 4 | Directional attacks | PASS | PASS: 96 of 96 recordings the same; within 3 units and 5 degrees in 96 of 96 | scenes side, fwd; `FO_Left_Slice`, `FO_Left_Slice`, `SL2_Overhead_Whip`; the stick to the side, and out of a run |
| 5 | Combo chains | FAIL | FAIL: 258 of 284 recordings the same; the same moves and damage in 276 of 284 | scenes fast4, critcombo, charged; `SFL_Vertical_Chop`, `SFE_LowSweep_Uppercut`, `SFL_Vertical_Chop`, `Anakin_Kill_Lunge`; three different ends; critcombo: 2.2 units and 0 degrees apart at tick 105 (`Anakin_Kill_Lunge`) |
| 6 | Character-specific attacks | FAIL | FAIL: 100 of 166 recordings the same, 1 differ because of the recording; the same moves and damage in 130 of 166 | scenes dooku, grievous, yoda, mace, vader, oldobi, serra, cin, charge, whirlwind; `SFO_High_Right_Swipe`, `SSE2_Backclock_Spin_Slice`, `Grievous_Atk_SFO`, `Grievous_atk_sse`; every class; mace: 3.1 units and 0 degrees apart at tick 85 (`Mace_Atk_SSL`); charge: 2.7 units and 1 degrees apart at tick 143 (`Grievous_Dash_Attack`); mace: 3.8 units and 0 degrees apart at tick 102 (`Mace_Atk_SSL`) |
| 7 | Manual blocking | PASS | FAIL: 14 of 26 recordings the same; the same moves and damage in 22 of 26 | scene blockheld; `Block2_SpinRight`, `Block2_React_SpinRight`; three attacks, no damage |
| 8 | Block release | PASS | FAIL: 30 of 32 recordings the same; the same moves and damage in 31 of 32 | scene release; `Idle`, `R1_Hit_Front`; the same attack hits after the key is up |
| 9 | Frontal block protection | PASS | PASS: 18 of 18 recordings the same; the same moves and damage in 18 of 18 | scene sp_behind; a held block stops the attacker in front, not the one behind; one block held all the time: stopped `SFO_Right_Slice_DS` mid front 0, `SFO_Right_Slice` mid front 0; hit by `Mace_Atk_SFO` mid back 40, `Mace_Atk_SSO` mid back 80 |
| 10 | Blocking while strafing | PASS | FAIL: 62 of 64 recordings the same; within 3 units and 5 degrees in 63 of 64 | scene strafe; `Block1_Right_Alt`, `Block1_React_Right_Alt` |
| 11 | Defensive hopping | PASS | FAIL: 48 of 50 recordings the same; within 3 units and 5 degrees in 49 of 50 | scenes hopback, hopleft, hopright, hopfwd; `Ana_Dodge_Back`, `Ana_Dodge_Left` |
| 12 | Blaster defense | PASS | NOT RUN: nobody shoots in a duel of the original; read from its code | scene sp_shots; troopers fire at a held block; block held: 9 turned aside, 1 stopped by the block; back turned: 4 hits |
| 13 | Perfect deflection | PASS | NOT RUN: nobody shoots in a duel of the original; read from its code | scene sp_perfect; block raised just before the shot arrives; block pressed anew every 14 ticks: 8 perfect, 3 turned aside, 1 back, 1 stopped by the block |
| 14 | Offensive shunts | FAIL | FAIL: 18 of 33 recordings the same; the same moves and damage in 30 of 33 | scenes shunt, shuntkick; `BlockShunt_R_In_Alt`, `BlockShunt_R_Alt`, `BlockShunt_R_Alt`, `Shunt_Atk_RoundHouseKick`; shuntkick: 19.8 units and 4 degrees apart at tick 191 (`R_OnBackGetup`); shuntkick: 19.9 units and 4 degrees apart at tick 193 (`R_OnBackGetup`) |
| 15 | Trap shunts | FAIL | FAIL: 10 of 14 recordings the same; the same moves and damage in 12 of 14 | scene trap; `TrapShunt_L_In`, `TrapShunt_L`; trap: 3.0 units and 0 degrees apart at tick 31 (`TrapShunt_React_L`); trap: 2.4 units and 0 degrees apart at tick 31 (`TrapShunt_React_L`) |
| 16 | Counter shunts | FAIL | FAIL: 3 of 4 recordings the same; the same moves and damage in 3 of 4 | scenes countershunt, counterfail; `BlockShunt_React_R_Alt`, `Shunt_CrescentKick_Dodge`, `BlockShunt_React_L_Alt_Failure`, `R4_Hit_Front`; the right key and a wrong one; countershunt: 9.3 units and 4 degrees apart at tick 160 (`Idle`); countershunt: 9.3 units and 4 degrees apart at tick 163 (`Idle`); counterfail: 20.4 units and 4 degrees apart at tick 192 (`R_OnBackGetup`) |
| 17 | Dodge and evasive movement | FAIL | FAIL: 59 of 66 recordings the same; within 3 units and 5 degrees in 61 of 66 | scenes hopleft, countershunt; `Ana_Dodge_Left`, `Shunt_CrescentKick_Dodge`; countershunt: 9.3 units and 4 degrees apart at tick 160 (`Idle`); countershunt: 9.3 units and 4 degrees apart at tick 163 (`Idle`) |
| 18 | Saber contact | PASS | PASS: 11 of 11 recordings the same; the same moves and damage in 11 of 11 | scenes blockheld, strafe; `Attack_Deflect_SFL`, `Attack_Deflect_SSE2`, `Attack_Deflect_SFO`, `Attack_Deflect_SFL`; the attacker is thrown back from the block |
| 19 | Saber clashes | PASS | FAIL: 1 of 2 recordings the same; the same moves and damage in 1 of 2 | scene clash; `SFO_Right_Slice_DS`; the original has no clash of its own: of two equal attacks one hits (COMBAT.md) |
| 20 | Saber-lock initiation | FAIL | FAIL: 0 of 4 recordings the same; the same moves and damage in 3 of 4 | scene lock; `SaberLock_In`, `SaberLock`; lock: 3.0 units and 0 degrees apart at tick 51 (`SaberLock_React`); lock: 5.1 units and 2 degrees apart at tick 51 (`SaberLock_React`) |
| 21 | Saber-lock struggle | FAIL | FAIL: 2 of 19 recordings the same; the same moves and damage in 17 of 19 | scenes lock, lockwin; `SaberLock_React`, `SaberLockStrugRight_React`, `SaberLockStrugRight`, `SaberLockStrugLeft`; nobody presses; the defender presses; lock: 3.0 units and 0 degrees apart at tick 51 (`SaberLock_React`); lockwin: 3.3 units and 0 degrees apart at tick 51 (`SaberLock_React`); lock: 5.1 units and 2 degrees apart at tick 51 (`SaberLock_React`); lockwin: 3.5 units and 0 degrees apart at tick 51 (`SaberLock_React`) |
| 22 | Saber-lock resolution | FAIL | FAIL: 2 of 12 recordings the same; the same moves and damage in 9 of 12 | scenes lockfast, lockheavy, lockother; `SaberLockBreak2`, `SaberLightGrapple2`, `SaberLockBreak2`, `SaberHeavyGrapple2`; both winners, both ends; lockfast: 2.5 units and 1 degrees apart at tick 51 (`SaberLock_React`); lockheavy: 8.3 units and 2 degrees apart at tick 380 (`R_OnBackGetup`); lockother: 5.2 units and 1 degrees apart at tick 391 (`SaberLightGrapple_React`); lockfast: 2.7 units and 0 degrees apart at tick 51 (`SaberLock_React`); lockheavy: 6.7 units and 2 degrees apart at tick 386 (`R_OnBackGetup`); lockother: 5.0 units and 1 degrees apart at tick 391 (`SaberLightGrapple_React`) |
| 23 | Cinematic blocking | FAIL | FAIL: 22 of 37 recordings the same; the same moves and damage in 25 of 37 | scene lunge; `Block2_Left`, `Block2_React_SpinLeft`; a lunge into a held block; lunge: 2.2 units and 0 degrees apart at tick 53 (`Anakin_Kill_Lunge`); lunge: 2.0 units and 0 degrees apart at tick 53 (`Anakin_Kill_Lunge`) |
| 24 | Choreographed exchanges | PASS | FAIL: 22 of 37 recordings the same; the same moves and damage in 25 of 37 | scene blockheld; `Block2_SpinRight`, `Block2_React_SpinRight`; a double windmill against a held block |
| 25 | Paired combat sequences | FAIL | FAIL: 66 of 127 recordings the same; the same moves and damage in 100 of 127 | scenes grab, shunt, lock; `Grab_GB_Human`, `Anakin_Grab_Launch_GB_Human`, `BlockShunt_React_R_Alt`; and the places of both; lock: 3.0 units and 0 degrees apart at tick 51 (`SaberLock_React`); lock: 5.1 units and 2 degrees apart at tick 51 (`SaberLock_React`) |
| 26 | Critical lunge | FAIL | FAIL: 2 of 6 recordings the same; the same moves and damage in 5 of 6 | scene finishweak; `Anakin_Kill_Lunge`, `Anakin_Kill_Lunge_Human_GB`; finishweak: 10.1 units and 0 degrees apart at tick 167 (`Fall_StandingF`); finishweak: 7.9 units and 0 degrees apart at tick 136 (`Kill_Lunge_GR`) |
| 27 | Get-up attacks | PASS | PASS: 12 of 12 recordings the same; the same moves and damage in 12 of 12 | scene getupcut; `R_OnBackGetup`, `SFO_Right_Slice_GU` |
| 28 | Hit detection | FAIL | FAIL: 50 of 83 recordings the same; the same moves and damage in 76 of 83 | scenes fast4, strong, side, fwd, runjump, airstrong, grievous, serra; every blow at the same tick as in the test program, one for each swing and blade; runjump: 2.3 units and 4 degrees apart at tick 76 (`JFO_Down_Slash_Forward1`); airstrong: 2.3 units and 0 degrees apart at tick 139 (`Idle`) |
| 29 | Damage | FAIL | FAIL: 121 of 158 recordings the same; the same moves and damage in 127 of 158 | scenes fast4, strong, charged, finishweak, lockfast, throw, stun, grip, lightning; every number as in the test program; finishweak: 10.1 units and 0 degrees apart at tick 167 (`Fall_StandingF`); lockfast: 2.5 units and 1 degrees apart at tick 51 (`SaberLock_React`); finishweak: 7.9 units and 0 degrees apart at tick 136 (`Kill_Lunge_GR`); lockfast: 2.7 units and 0 degrees apart at tick 51 (`SaberLock_React`); lightning: other moves, times or damage than the test program |
| 30 | Knockdown | FAIL | FAIL: 16 of 18 recordings the same; the same moves and damage in 17 of 18 | scenes push, grabkd, shuntkick; `Fall_Land_OnBack`, `R_OnBack`, `Grab_KD_GR`; grabkd: 2.0 units and 0 degrees apart at tick 75 (`Anakin_Grab_KD_GB_Human`); shuntkick: 19.8 units and 4 degrees apart at tick 191 (`R_OnBackGetup`); shuntkick: 19.9 units and 4 degrees apart at tick 193 (`R_OnBackGetup`) |
| 31 | Recovery | PASS | FAIL: 19 of 20 recordings the same; the same moves and damage in 20 of 20 | scenes getup, liefast; `R_OnBackGetup`, `Alt_Idle`, `R_OnBackGetup`, `Alt_Idle` |
| 32 | Finishing moves | FAIL | FAIL: 2 of 9 recordings the same; the same moves and damage in 5 of 9 | scenes finishweak, finishground; `Kill_Lunge_GR`, `Fall_StandingF`, `Ground_Finisher_Light`; finishweak: 10.1 units and 0 degrees apart at tick 167 (`Fall_StandingF`); finishground: 4.3 units and 0 degrees apart at tick 84 (`R3_Hit_OnBack`); finishweak: 7.9 units and 0 degrees apart at tick 136 (`Kill_Lunge_GR`) |
| 33 | Root-motion attacks | FAIL | FAIL: 314 of 362 recordings the same; within 3 units and 5 degrees in 235 of 362 | scenes fast4, strong, critical, charged, whirlwind, runjump, mace, yoda, charge; places of both fighters at every tick, at most 2 units and 5 degrees apart; runjump: 2.3 units and 4 degrees apart at tick 76 (`JFO_Down_Slash_Forward1`); mace: 3.1 units and 0 degrees apart at tick 85 (`Mace_Atk_SSL`); charge: 2.7 units and 1 degrees apart at tick 143 (`Grievous_Dash_Attack`); critical: 2.1 units and 0 degrees apart at tick 53 (`Anakin_Kill_Lunge`); mace: 3.8 units and 0 degrees apart at tick 102 (`Mace_Atk_SSL`) |

## Why lines are not the same

In the game, against the test program:

* **Paired moves** (shunts, locks, executions): both fighters move in the same picture and each sees the other one where he was a moment before. That
  is the likely reason why the pair begins up to 4 degrees and a few units differently; the way then adds up. Moves, times and damage stay the same.
* **Who is struck in the air or runs** is a few units elsewhere, probably for the same reason.
* **Lightning:** which of three shivers the victim shows is drawn by lot.

Against the recordings of the original:

* The original draws the held one into place with a physical joint; he starts a picture later and lags by 1 to 5 units.
* The same hit one or two pictures earlier or later; the cause was not found.
* Feet, hands and grapples are measured against the whole body, in the original against single limbs (a decision, `COMBAT.md`).
* The original reads the pad once in two ticks, so a key can take effect a tick later than it was pressed.

Two faults were found by these scenes and mended: an attacker could go through his opponent when both moved in the same picture, and somebody who
leaped over an opponent took his head for the ground and broke off the attack.
