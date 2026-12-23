# How the Revenge of the Sith fighters are built into NicJK

For programmers. What a player sees is in [PLAYING](PLAYING.md), the files of the original are in [FORMATS](FORMATS.md).

## The idea

The original keeps its moves in functions of its program. `tools/rots` reads those functions on the player's PC and writes them as
instructions for a small machine into `rots.dat`. The engine has an interpreter for these instructions, the movement step, and the
rules between fighters. So the moves, links, windows and times are those of the original, and NicJK contains no part of the game.

    your copy of the game --tools/rots--> bodies, skeletons, animations (.glm, .gla, animation.cfg, clips.txt, rots.cfg)
                                          rots.dat (moves, attack and reaction tables)
                                                |
                          bg_rots*.c (interpreter, rules)  --  the same code on the server, the client and in tests/rots

## Files

| File | Work |
|---|---|
| `codemp/game/bg_rots.h` | the contract: records of `rots.dat`, state of a fighter, callbacks, network layout. The tools follow it |
| `bg_rots.c` | loads and checks `rots.dat`, runs the instructions, plays sequences, works out the wanted movement |
| `bg_rots_script.c`, `bg_rots_force.c` | the functions that a move can call |
| `bg_rots_rules.c` | hits, reactions, blocks, counters, pairs, saber lock, Force, rating (server and test program) |
| `bg_rots_body.c` | body capsules, blades and attachment points from the skeleton |
| `bg_pmove_rots.c` | the movement step, included at the end of `bg_pmove.c` |
| `g_rots.c`, `g_rots_log.c` | the server's side: who is a fighter, health, meeting other fighters and shots, console commands, logs |
| `ai_rots.c` | bots and NPCs |
| `codemp/cgame/cg_rots.c` | prediction, pose, layers, sounds of the frames, HUD |
| `codemp/rd-common/g2_bonemix.h` | exact rotation between two frames, for all renderers |
| `tools/rots`, `tests/rots` | the tools; the test program that plays fights without the engine |

## Who is a fighter

A model folder with `rots.cfg` names the class. The body and the class are separate, so any body on these skeletons can have any
class. The server decides at each new life (`G_RotsSpawn`): its own `rots.dat`, `g_rotsCombat 1`, and a client whose `rots.dat` has the
same sum (userinfo `rotsdat`). Otherwise the player gets the ordinary body that `rots.cfg` names. A fighter has the flag
`EF_ROTS_COMBAT`; `BG_IsRots( ps )` is the one question that every hook asks first. **Nothing else in the game changes for the others.**

The same characters also exist on Jedi Academy's skeleton (`rots_<name>_ja`). Those are ordinary player models: no `rots.cfg`, no flag,
Jedi Academy's own combat. Which of the two someone plays is chosen by the model.

## Time

The rules count 60 ticks a second. Tick number = `commandTime * 60 / 1000`. `Pmove` cuts its steps at the borders of ticks; the step that
reaches a border runs one tick. Drawing and network use the values between two ticks.

A tick has three parts:

1. the fighter's own tick (`BG_RotsTick`): input, instructions, frame, root motion, wanted movement. Server and client.
2. what a fighter wants from others becomes orders (`BG_RotsRunOrders`). Those of a paired move are carried out at once (`BG_RotsPairOrders`). Server.
3. the judgement of a tick (`BG_RotsResolveTick`), once every fighter has it behind them. So ping does not decide who
   hit first. Server.

## Movement

The root track of a clip moves the fighter where the sequence says so; the bone itself is held in place, so nothing moves twice. The
step uses `PM_StepSlideMove`. A velocity that did not come from the rules (jump pad, explosion) is noticed by comparing the velocity
with the one written last.

## Network

No new fields. For the owner the state is packed into `ps.ammo[10..15]`, which a fighter with only a saber does not use; for everybody
else the sequence and the exact frame are in `entityState.pos.trDuration`; the second layer is in `ps.rocketTargetTime` and
`apos.trDuration`. Section 8 of `bg_rots.h` has the bits. A demo therefore needs nothing special.

The client keeps its state for each command. When a snapshot arrives, it compares: equal, small difference (take the numbers of the
server) or another sequence (enter it, run its ticks silently). What others do to a fighter is never predicted.

## Health and other fighters

A fighter has 1000 points and one tenth of them as Jedi Academy's health. Between two such fighters the original's numbers count. Against
everybody else `g_rotsDamageToOthers` and `g_rotsDamageFromOthers` translate. Jedi Academy's parries, blocks and shots are asked through their own
functions, and `WP_SaberCanBlock` gets the answer of the original's block when a ROTS fighter is attacked.

## Data that is wrong or missing

`rots.dat` is checked when it is loaded: version, sum, sizes, every index. A sequence that needs a function the engine does not know is
marked and never starts; `rots incomplete` lists them. Without the file nobody is a fighter and the game runs as before.

## Tests

    tests/rots/duel.c        scenes with keys at exact ticks, random fights, damage tables, lag and loss of the client
    tests/rots/pairs.py      paired moves of all classes
    tests/rots/replay.py     recordings of the original against these rules
    tools/rots/tests         formats, export, moves, characters for Jedi Academy, porting, window

In the game `rots keys` plays the same scenes, and `rots log` writes the same columns as the recordings of the original.
[ACCEPTANCE](ACCEPTANCE.md) has what was tested and what was not.

## Adding something

* **A function for moves:** write it in `bg_rots_script.c`, add its line to the table at the end and to `xbe/known_*.json`.
* **A field in `rots.dat`:** change `bg_rots.h` and `xbe/dat.py`, raise `ROTS_DAT_VERSION`; old files are refused with a message.
* **A setting:** `g_xcvar.h`; it reaches the clients through the 10th number of `njkx` (`G_RotsRules`).
