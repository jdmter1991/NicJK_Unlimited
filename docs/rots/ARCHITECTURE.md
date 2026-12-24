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
| `codemp/cgame/cg_rots_show.c` | effects, sounds, trails and glow that the moves order; the tables say what of Jedi Academy stands for what |
| `cg_rots_cape.c`, `cg_rots_arms.c` | capes where no animation moves them; the lower arms, sabers and gun of General Grievous |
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

The rules never see a place between two ticks. When one fighter asks where another is (`Env_Other` in `g_rots.c`), he gets the place at
the end of the other's last tick, not `ps.origin`, which may lie halfway through a step. A player with a delay is asked about the moment he saw.

## Movement

The root track of a clip moves the fighter where the sequence says so; the bone itself is held in place, so nothing moves twice. The
step uses `PM_StepSlideMove`. A velocity that did not come from the rules (jump pad, explosion) is noticed by comparing the velocity
with the one written last.

## Network

No new fields. For the owner the state is packed into `ps.ammo[10..15]`, which a fighter with only a saber does not use; for everybody
else the sequence and the exact frame are in `entityState.pos.trDuration`; the second layer is in `ps.rocketTargetTime` and
`apos.trDuration`. Section 8 of `bg_rots.h` has the bits. A demo therefore needs nothing special. `ps.rocketTargetTime` is a float that holds
bits, no number: only `BG_RotsLayerToState` and `BG_RotsLayerFromState` may touch it. On players without the flag these places are free for others.

What a fighter shows and what no frame tells (which way his script went, which weapons are put away or lit, whether Grievous has parted his
arms) is one more word, `ROTS_SHOW_*`: `apos.trTime` for everybody else, `ps.rocketLockTime` for the owner, who may be followed or recorded
(`BG_RotsShowToState`, `BG_RotsShowFromState`).

The client keeps its state for each command. When a snapshot arrives, it compares: equal, small difference (take the numbers of the
server) or another sequence (enter it, run its ticks silently). What others do to a fighter is never predicted.

## Capes and the arms of Grievous

A slot of `rots.dat` names the animation of the cape that belongs to its sequence, if the original has one (`rotsSlot_t.cape`). It is played on
the first bone of the cape, over the animation of the body: same frame, same blending. Without one, `cg_rots_cape.c` hangs three strands of
cloth from the back and both shoulders and turns the bones after them. The original does it with a net of nine by nine points: they have no
momentum, they only sink, keep their distances and lie on legs and trunk. Only bodies with a line `cape` in `rots.cfg` ask for either.

What hangs on a body needs its bones as the animation has them in this very picture. The body that is drawn cannot tell: its cape is turned
already, and the Vulkan renderer hands out the bones of the last picture it drew. So `CG_RotsTwin` keeps a copy with the same animations that
is never drawn. The cloth asks it, and the hilts of Grievous' lower hands. It exists only while somebody asks.

Grievous begins with two arms. The key for the saber's style parts them, `SwitchArms` and `SwitchArms2` ask the rules for the other set, and
from then on four blades strike. `cg_rots_arms.c` draws what the word above says: the second pair of arms, the hilts in its hands, and with
`CG_AddSaberBlade` their blades. With four arms his Force runs down; when it is empty he folds them again by himself.

## What the moves order for eye and ear

One function in six that a move calls only shows something: an effect at a bone, a sound, a trail, the glow of a charged blow, a slower
clock, a shake of the pad. The rules skip them (`ROTSK_PRESENTATION`), and the server sends nothing for them. Instead every client
lets a second, quiet copy of each fighter's script run along with the frames that it draws (`BG_RotsShowStart`, `BG_RotsShowFrame`,
`BG_RotsShowLeave`), and carries out only these calls. So nothing depends on `sv_fps` or on lost packets.

A copy knows neither the keys nor the Force of the other fighter. How his script decided is in the word `ROTS_SHOW_*` (see Network): a
charged blow, an opponent in the grasp, enough Force, full health, four arms. When the news of a charged blow comes late, the copy runs
once more from the start, and only the last frames of it are loud (`Shine_Late`). The last frames of a sequence are mostly never drawn,
and many orders stand just there, so the copy catches up to the frame at which the script went on (`Tail_Run`). A
sequence that plays again although it is not marked as a loop, like Grievous' charge, goes on counting (`Goes_Round`). An order that was
carried out is remembered for a quarter of a second, so that a corrected prediction does not do it twice.
Whoever comes into view gets what lasts, not the sounds and flashes of the way there.

`cg_rots_show.c` has five tables: sounds, voices, effects, functions, and the effects that the original makes together with a fighter
(`showMade`), whose scripts only say "begin" and "end". A line has the name in the original, ours, and a note. Three
things can stand there: something of Jedi Academy; `ELSEWHERE`, when other code shows it already; `LEFT_OUT` with the reason. The
console command `rots_shows` lists what is shown otherwise or not at all, and every name of the present `rots.dat` for which there is no
line. `cg_rotsDebug 2` prints each order when it is carried out.

## Health and other fighters

A fighter has 1000 points and one tenth of them as Jedi Academy's health. Between two such fighters the original's numbers count. Against
everybody else `g_rotsDamageToOthers` and `g_rotsDamageFromOthers` translate. Jedi Academy's parries, blocks and shots are asked through their own
functions, and `WP_SaberCanBlock` gets the answer of the original's block when a ROTS fighter is attacked.

## Data that is wrong or missing

`rots.dat` is checked when it is loaded: version, sum, sizes, every index. A sequence that needs a function the engine does not know is
marked and never starts; `rots incomplete` lists them. Without the file nobody is a fighter and the game runs as before.

## Tests

    tests/rots/duel.c        scenes with keys at exact ticks, random fights, damage tables, lag and loss of the client, orders of the moves
    tests/rots/bots.c        the bots: ways, teams, saber lock, healing, defence, fights of all classes
    tests/rots/pairs.py      paired moves against the times of the original
    tests/rots/replay.py     recordings of the original against these rules
    tests/rots/scenes.py     two fighters with fixed keys in the running game (scenes.txt) against these rules
    tools/rots/tests         formats, export, moves, characters for Jedi Academy, porting, window

In the game `rots keys` plays the same scenes, and `rots log` writes the same columns as the recordings of the original. So the three
hang together: the recordings show what the original does, `replay.py` whether the rules do the same, `scenes.py` whether the game with
its own movement, its network and its server frames still does what the rules say.
[ACCEPTANCE](ACCEPTANCE.md) has what was tested and what was not.

## Adding something

* **A function for moves:** write it in `bg_rots_script.c`, add its line to the table at the end and to `xbe/known_*.json`.
* **A field in `rots.dat`:** change `bg_rots.h` and `xbe/dat.py`, raise `ROTS_DAT_VERSION`; old files are refused with a message.
* **Another effect or sound:** one line in a table of `cg_rots_show.c`. An effect must exist as `effects/<name>.efx`.
* **A setting:** `g_xcvar.h`; it reaches the clients through the 10th number of `njkx` (`G_RotsRules`).
