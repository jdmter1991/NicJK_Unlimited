# Revenge of the Sith fighters in NicJK (branch ROTS)

This branch adds the characters of *Star Wars Episode III: Revenge of the Sith* (Xbox, 2005) to NicJK, in two ways that can be
chosen for each character:

* **ROTS-native**: the original skeleton, the original animations and the original movement and lightsaber combat.
* **JA-native**: the same characters on Jedi Academy's skeleton with Jedi Academy's own combat.

A separate tool will put Jedi Academy models on the original skeletons.

**No file of the game is in this repository, and nothing extracted from one.** Everything is made on your own PC from your own
copy of the game. The tools only read that copy, they never change it.

## State (22 December 2026)

| Part | State |
|---|---|
| Readers for the game's archives, meshes, animations and tables | done, tested against real data |
| Export of 15 bodies with their hilts and 2,759 animations on the original skeletons | done, compared with the original's own skinning; seen in the game with the right pose, textures and hilt (standing only) |
| Exact motion between two frames (`codemp/rd-common/g2_bonemix.h`) | written for all four renderers, measured; the Vulkan renderer and the dedicated server are built, the others not yet |
| Original movement and combat | in work: the complete reader of the moves and the program part that plays them |
| JA-native characters, porting tool, menus, comparison with the original | not started |

The bodies can be chosen as player models (`rots_anakin`, `rots_yoda` ...), but they only borrow a few animations under Jedi Academy rules; their own combat is not
there yet. All other modes of NicJK behave as before.

## Tools

    python tools/rots/rots.py check  GAME              checks that all archives are complete and readable
    python tools/rots/rots.py native GAME -o FOLDER    writes the bodies, hilts and animations for NicJK

    --bodies-only                                      with `native`: leaves the skeletons and animations as they are

The tool refuses to write into the game's folder and into a folder of source code. `GAME` is the folder with the files of the disc. Python 3.9 or newer and numpy are needed.

    python -m unittest tests.test_formats              tests without the game (in tools/rots)
    ROTS_GAME=... python -m unittest tests.test_game   tests with your own copy of it
