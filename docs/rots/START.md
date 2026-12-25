# From your disc to a fight

**The short way:** `NicJK_Pack_Builder.bat` in the folder `nicjk/tools` of your game does all of this by itself, also from a disc image (`.iso`): see the
[README](../../README.md#revenge-of-the-sith-and-the-old-republic-you-need-your-own-copies). This page is for those who want to make the parts themselves.

You need your own copy of *Star Wars Episode III: Revenge of the Sith* for the Xbox, unpacked into a folder (`GAME`: the folder with
`default.xbe` and `pak`), Jedi Academy (`JA`: its folder `base`), NicJK from this branch, and Python 3.9 or newer with numpy and Pillow
(`pip install numpy pillow`). `GAME` and `JA` are only read. `FOLDER` is a new, empty folder of yours.

    python tools/rots/rots.py check GAME          are all archives complete and readable

## The window

    python tools/rots/rots.py serve GAME --ja JA -o FOLDER --open

shows everything before anything is written:

| Tab | What for |
|---|---|
| Characters | every original character with textures, skeleton and all his animations; the same character on Jedi Academy's skeleton beside it, and the export of both |
| Fighters | how each fighter fights: his moves with animation, damage and rules; and the logs of fights in the game |
| Combat tables | the original tables behind it |
| Jedi Academy to ROTS porting | your own models on the original skeletons ([PORTING](PORTING.md)) |

The same steps on the command line are below.

## A. The original character with the original fighting

    python tools/rots/rots.py native GAME -o FOLDER
    python tools/rots/rots.py dat    GAME -o FOLDER/ext_data/rots

1. `native` writes 22 bodies, their weapons, the nine skeletons and 1,814 different animations (5,917 in all, as many skeletons share them). `dat` writes `rots.dat`: the moves, the rules and the
   numbers of the fighters, read from the game's own program and tables.
2. Pack the contents of `FOLDER` (the folders `models`, `ext_data`, `gfx` and so on, not `FOLDER` itself) as a zip file, call it
   `zz_rots.pk3` and put it into the `nicjk` folder of your game or into `base`. Server and players need the same file.
3. Start NicJK and choose a character whose name begins with "ROTS", or type `model rots_anakin` in the console.
4. How to fight: [PLAYING](PLAYING.md). Which key does what is also in the game: options, tab for sabers, page **Episode III**.

Better hilts, if you have a saber pack with them (it must stay installed; the colours, sounds and blades of the original stay):

    python tools/rots/rots.py hilts GAME PACK.pk3 [PACK2.pk3 ...] -o zz_rots_zhilts.pk3

An opponent: `addbot "ROTS Obi-Wan Kenobi" 5`, or with cheats `npc spawn rots_obi`.

## B. The same character with Jedi Academy's fighting

    python tools/rots/rots.py ja GAME JA -o FOLDER

These characters stand on Jedi Academy's skeleton, move with the original animations and fight with Jedi Academy's rules, also in
its other saber systems. Their names end with `_ja` (`model rots_yoda_ja`). Pack the folder in the same way. They need nothing from part
A and can play in the same match. What happens with the way that an animation covers by itself, how to correct a bone, and what the
settings are: [JA_VERSIONS](JA_VERSIONS.md).

## C. A model of yours with the original fighting

[PORTING](PORTING.md) shows it step by step. The result needs the skeletons and `rots.dat` of part A.

## Which one do I have?

The body decides, for each character: `rots_yoda` fights by the original rules, `rots_yoda_ja` by those of Jedi Academy, and every other
model plays as it always did. The host can switch the original rules off (`g_rotsCombat 0`, from the next map on).

## When something does not work

| You see | Reason |
|---|---|
| an ordinary Jedi instead of the fighter, and a line in the chat | the line says what is missing: `rots.dat`, the body, or the host has switched the rules off |
| "version ..., this program needs ..." | `rots.dat` was made with another version of the tools: run `dat` again |
| your model is a black or white figure | the pack of the textures is missing |
| your own fighter stands still in a move | `cg_rotsDebug 1` shows the move and its reason; `rots log NAME` writes the fight down for the window |

Do not give the made files to others: they contain the game's models, animations and textures. Everybody makes them from a copy of their own.
