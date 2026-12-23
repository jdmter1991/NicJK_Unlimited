# Revenge of the Sith fighters in NicJK (branch ROTS)

This branch adds the characters of *Star Wars Episode III: Revenge of the Sith* (Xbox, 2005) to NicJK, in two ways that can be
chosen for each character:

* **ROTS-native**: the original skeleton, the original animations and the original movement and lightsaber combat.
* **JA-native**: the same characters on Jedi Academy's skeleton with Jedi Academy's own combat.

A separate tool will put Jedi Academy models on the original skeletons.

**No file of the game is in this repository, and nothing extracted from one.** Everything is made on your own PC from your own
copy of the game. The tools only read that copy, they never change it.

More: [how to play](PLAYING.md), [how it is built into the engine](ARCHITECTURE.md), [file formats](FORMATS.md),
[what was tested](ACCEPTANCE.md).

## State (22 December 2026)

| Part | State |
|---|---|
| Readers for the game's archives, meshes, animations and tables | done, tested against real data |
| Export of 15 bodies with their hilts and 2,759 animations on the original skeletons | done, compared with the original's own skinning; seen in the game with the right pose, textures and hilt (standing only) |
| Exact motion between two frames (`codemp/rd-common/g2_bonemix.h`) | written for all four renderers, measured, all four built; only Vulkan has been looked at in the game |
| Reader of the moves (`rots.py moves`) and the data file for the engine (`rots.py dat`) | written; 1,497 sequences and 289 functions of the original read without a gap |
| Original movement and combat (`codemp/game/bg_rots*.c`, `g_rots.c`, `cg_rots.c`) | written: movement, combination trees, blocks, counters, saber lock, Force powers, thrown saber, deflecting shots, reactions, computer opponents. Tested in a program without the engine (`tests/rots`); saber lock, shunt and trap shunt keep the recorded times of the original. Tests in the game have only begun; the latest changes of the client compile but have not been tried in the game |
| JA-native characters (`rots.py ja`) and porting tool (`rots.py port`) | written, being checked by a second reader |
| Window with a view of models and animations (`rots.py serve`) | written, tests pass; not yet part of Durasteel Studio |
| Comparison with the original, regression tests | not started |

Servers and players without `rots.dat` and the bodies see no difference: every hook asks first whether the player is such a fighter.
Diagnostics, off by default: `cg_rotsDebug 1` shows the state of the own fighter and of the target; on the server `rots` lists the
fighters, `rots log NAME` writes every tick and every blow to `rots_logs/NAME.csv` and `NAME_events.csv`, `rots log` ends it.
Settings: `g_rotsCombat` (0 = the bodies are shown as an ordinary character), `g_rotsRating`, `g_rotsDamageToOthers`, `g_rotsDamageFromOthers`.

## Tools

    python tools/rots/rots.py check  GAME              checks that all archives are complete and readable
    python tools/rots/rots.py native GAME -o FOLDER    writes the bodies, hilts and animations for NicJK
    python tools/rots/rots.py dat    GAME -o FOLDER    writes the moves of the fighters as rots.dat
    python tools/rots/rots.py ja     GAME JA -o FOLDER writes the characters on Jedi Academy's skeleton (JA = its base folder)
    python tools/rots/rots.py port   --help            player models of Jedi Academy on the original skeletons, chosen one by one
    python tools/rots/rots.py serve  GAME --ja JA --open   all of this in a window

    --bodies-only                                      with `native`: leaves the skeletons and animations as they are

The tool refuses to write into the game's folder and into a folder of source code. `GAME` is the folder with the files of the disc. Python 3.9 or newer and numpy are needed.

    python -m unittest tests.test_formats              tests without the game (in tools/rots)
    ROTS_GAME=... python -m unittest tests.test_game   tests with your own copy of it
