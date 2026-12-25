# Revenge of the Sith fighters in NicJK (branch ROTS)

This branch adds the characters of *Star Wars Episode III: Revenge of the Sith* (Xbox, 2005) to NicJK, in two ways that can be
chosen for each character:

* **ROTS-native**: the original skeleton, the original animations and the original movement and lightsaber combat.
* **JA-native**: the same characters on Jedi Academy's skeleton with Jedi Academy's own combat.

A separate tool puts Jedi Academy models of your choice on the original skeletons ([PORTING](PORTING.md)).

**No file of the game is in this repository, and nothing extracted from one.** Everything is made on your own PC from your own
copy of the game. The tools only read that copy, they never change it.

**Start here:** `NicJK_Pack_Builder.bat` in `nicjk/tools` of your game makes all packages; [from your disc to a fight](START.md) shows the single steps. More: [how to play](PLAYING.md), [how the combat works](COMBAT.md), [how to port a model](PORTING.md), [how it is built into the engine](ARCHITECTURE.md), [file formats](FORMATS.md),
[what was tested](ACCEPTANCE.md), [where the knowledge comes from](SOURCES.md).

## State (24 December 2026)

| Part | State |
|---|---|
| Readers for the game's archives, meshes, animations, tables and its program | done, tested against real data |
| 22 bodies with their weapons and 1,814 different animations on nine original skeletons (5,917 in all) (`rots.py native`) | done, compared with the original's own skinning |
| Exact motion between two frames (`codemp/rd-common/g2_bonemix.h`) | in all four renderers; seen in the game in rd-nicjk, rd-rend2t and rd-vulkant |
| The moves (`rots.py moves`) and the data file for the engine (`rots.py dat`) | done; 1,497 sequences and 289 functions of the original read without a gap |
| Original movement and combat (`codemp/game/bg_rots*.c`, `g_rots.c`, `cg_rots.c`) | in the game: movement, combination trees, blocks, counters, saber lock, Force powers, thrown saber, deflected shots, reactions, throws and finishers, computer opponents. What was tested and how: [ACCEPTANCE](ACCEPTANCE.md) |
| Comparison with recordings of the original program | done: 1,627 of 1,807 recordings show the same moves and the same damage; 1,213 of 1,918 are the same in every tick |
| Characters on Jedi Academy's skeleton (`rots.py ja`) | playable: the engine moves the player along the animation's own way (`g_rootMotion`). Not made for the six fighters that only the computer plays in the original |
| Sets of moves for any model of Jedi Academy (`rots.py ja --set`), with human proportions for Serra Keto and Yoda too, and `showcase` to see them beside Jedi Academy's | made; seen in the game in samples, not every move; [JA_VERSIONS](JA_VERSIONS.md#sets-for-any-model) |
| Jedi Academy models on the original skeletons (`rots.py port`) | done; ported models were played in the game. Its limits: [PORTING](PORTING.md#what-it-cannot-do) |
| Window with a view of models, animations, fighters and tables (`rots.py serve`) | done; a small module that shows it inside Durasteel Studio is written and waits for its owner's agreement |
| Capes: the original's own animations, and hanging cloth where it has none; Grievous' four arms and sabers (`cg_rots_cape.c`, `cg_rots_arms.c`) | done, seen in the game on all six capes |
| Character menu: tabs for the models of each skeleton: All, JA, ROTS, SWTOR, WoW, Other (`ui_modelstyle.c`) | done, seen in the game |
| The effects and sounds that the original orders | done with Jedi Academy's own effects and sounds; a few are left out on purpose, `rots_shows` lists them with the reason |

Servers and players without `rots.dat` and the bodies see no difference: every hook asks first whether the player is such a fighter.
Diagnostics, off by default: `cg_rotsDebug 1` shows the state of the own fighter and of the target; on the server `rots` lists the
fighters, `rots log NAME` writes every tick and every blow to `rots_logs/NAME.csv` and `NAME_events.csv`, `rots log` ends it.
Settings: `g_rotsCombat` (0 = the bodies are shown as an ordinary character), `g_rotsRating`, `g_rotsDamageToOthers`, `g_rotsDamageFromOthers`. The keys are in the options menu: the tab for sabers, page **Episode III**.

## Tools

    python tools/rots/rots.py check  GAME              checks that all archives are complete and readable
    python tools/rots/rots.py native GAME -o FOLDER    writes the bodies, hilts and animations for NicJK
    python tools/rots/rots.py dat    GAME -o FOLDER    writes the moves of the fighters as rots.dat
    python tools/rots/rots.py ja     GAME JA -o FOLDER writes the characters on Jedi Academy's skeleton (JA = its base folder)
    python tools/rots/rots.py map    GAME SET          which bones belong together there, and how to change that: JA_VERSIONS.md
    python tools/rots/rots.py port   --help            player models of Jedi Academy on the original skeletons, chosen one by one
    python tools/rots/rots.py hilts  GAME PACK -o PK3  the fighters hold the hilts of a saber pack that you have
    python tools/rots/rots.py serve  GAME --ja JA --open   all of this in a window

    --dat rots.dat --logs FOLDER                       with `serve`: the tab "Fighters", see below

    --bodies-only                                      with `native`: leaves the skeletons and animations as they are

The window's tab "Fighters" shows how each character fights: health, Force, all his moves with their animation, damage, power, distance
and rules, the windows in which he can counter, and which characters fight like that. With the folder `rots_logs` it also opens the logs
of fights in the game: every change of a move with its reason, the keys, health, distance and open windows, and every blow. A click on a
line shows the move in the view at the frame of that tick.

The tool refuses to write into the game's folder and into a folder of source code. `GAME` is the folder with the files of the disc. Python 3.9 or newer and numpy are needed.

    python -m unittest discover tests                  tests, in tools/rots; those that need the game are left out without it
    ROTS_GAME=... python -m unittest tests.test_game   tests with your own copy of it
    python tests/rots/run.py FOLDER                    the rules without the engine: a made-up fighter, wild input, 200 damaged files
    python tests/rots/run.py FOLDER ROTS.DAT           the same with your rots.dat: all rules, fights of the computer opponents

GitHub runs the tests that need no file of the game after every change (`.github/workflows/rots.yml`).
