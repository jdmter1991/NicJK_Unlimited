# Combat acceptance table for the Revenge of the Sith fighters

Status **in the game** (PASS, FAIL, BLOCKED, NOT RUN, or PARTLY with what was seen) counts only what was seen in the running NicJK. The column "test program"
says what `tests/rots/duel.c` showed: the same rules and the same data as in the game, but without the engine. It is no
substitute for a game test. "Original" is the comparison with the original program.

Last change: 22 December 2026, 23:05. `tests/rots/pairs.py` holds the times of the original's recordings.

| # | Mechanic | In the game | Test program | Original | Evidence, remarks |
|---|---|---|---|---|---|
| 1 | Fast attacks | PARTLY: seen at 1280x720, no opponent yet | works | NOT RUN | `SFO_Right_Slice_DS`, then `SFL_Vertical_Chop` as in the original; `duel moves`, all ten classes |
| 2 | Strong attacks | PARTLY: seen at 1280x720, no opponent yet | works | NOT RUN | `SSO_Delayed_Smash`; `duel moves` |
| 3 | Critical strikes | NOT RUN | works | NOT RUN | `duel moves`, table damage 100 to 200 |
| 4 | Directional attacks | NOT RUN | works | NOT RUN | strikes to the side and back hit a victim who stands there |
| 5 | Combo chains | PARTLY: seen at 1280x720, no opponent yet | works | NOT RUN | fast, fast in the game; `duel play`: "60 fast, 85 fast, 110 fast" |
| 6 | Character-specific attacks | NOT RUN | works | NOT RUN | `duel moves` for each class |
| 7 | Manual blocking | NOT RUN | works | NOT RUN | `duel moves`, column "blocks" |
| 8 | Block release | NOT RUN | works | NOT RUN | |
| 9 | Frontal block protection | NOT RUN | works | NOT RUN | |
| 10 | Blocking while strafing | NOT RUN | works | NOT RUN | |
| 11 | Defensive hopping | NOT RUN | works | NOT RUN | block + direction + jump: `Dodge_*`, 99 to 125 units |
| 12 | Blaster defense | NOT RUN | works | NOT RUN | `duel shots`: 12 cases of 60 runs for each class |
| 13 | Perfect deflection | NOT RUN | works | NOT RUN | `duel shots`; also the super deflection |
| 14 | Offensive shunts | NOT RUN | works | NOT RUN | a shunt lasts 43 ticks and leads the victim past the holder as recorded (62, 33, 61 units); the kick after it does 70 |
| 15 | Trap shunts | NOT RUN | works | times agree | `pairs.py`: blow of 70 after 75 ticks, fall after 78 |
| 16 | Counter shunts | NOT RUN | works | NOT RUN | |
| 17 | Dodge and evasive movement | NOT RUN | works | NOT RUN | the same moves, and the dodge after a shunt |
| 18 | Saber contact | NOT RUN | works | NOT RUN | |
| 19 | Saber clashes | NOT RUN | not looked at | NOT RUN | |
| 20 | Saber-lock initiation | NOT RUN | works | NOT RUN | |
| 21 | Saber-lock struggle | NOT RUN | works | times agree | `pairs.py`: 60 ticks lock, 82 for one full way; whoever presses more pushes; turning back goes over to the other side (corrected on 22 December) |
| 22 | Saber-lock resolution | NOT RUN | works | times agree | the winner's two follow-ups, damage 40 + 40 + 40 + 80 in Versus |
| 23 | Cinematic blocking | NOT RUN | works | NOT RUN | a lunge into a held block: `Block2_React_SpinLeft` |
| 24 | Choreographed exchanges | NOT RUN | not looked at | NOT RUN | |
| 25 | Paired combat sequences | NOT RUN | works | places agree | the held fighter stands where the partner track of his clip says, 0.1 units from the recording |
| 26 | Critical lunge | NOT RUN | works | NOT RUN | |
| 27 | Get-up attacks | NOT RUN | works | NOT RUN | fast while getting up: `SFO_Low_Right_Glide_GU` |
| 28 | Hit detection | NOT RUN | works | NOT RUN | one hit for each victim, blade and swing |
| 29 | Damage | NOT RUN | works | NOT RUN | |
| 30 | Knockdown | NOT RUN | works | NOT RUN | |
| 31 | Recovery | NOT RUN | works | NOT RUN | |
| 32 | Finishing moves | NOT RUN | works | NOT RUN | critical on somebody who lies: `Ground_Finisher_*`, or the lunge of the class; all ten classes have one |
| 33 | Root-motion attacks | NOT RUN | works | NOT RUN | places of the clips are in `rots.dat` |
