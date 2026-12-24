# Putting a Jedi Academy model on an original skeleton

The porting tool takes a player model of your Jedi Academy installation (Kyle, a mod, a model from Durasteel Studio) and makes a
**new** model from it that moves and fights like a character of Revenge of the Sith: Kyle as Anakin, for example.

* Nothing is converted unless you choose it. There is no "convert all".
* Your model, its pack, its skeleton and the original skeletons are only read. The result has a name of its own (`kyle_rots`).
* The result contains the shape of the model, but no skeleton, no animation and (unless you ask for them) no textures.

You need the unpacked disc of the game (`GAME`), the folder `base` of Jedi Academy (`JA`), and Python 3.9 or newer with numpy and
Pillow. The original characters must be in your game too, all of them: make them with `rots.py native` (see [README](README.md)).
The skeletons, the animations and the hilts are there.

## In the window

    python tools/rots/rots.py serve GAME --ja JA -o FOLDER --open

Then the tab **Jedi Academy to ROTS porting**. `FOLDER` is where results go; it cannot lie in the game, in Jedi Academy (all of
`GameData`) or in source code.

1. **Model.** Type a part of the name and click the model. You see it as it is, with its bones; nothing has been converted yet.
   Models in another folder or pack: **Models from another folder**, then **Add**; a model that is converted already is converted
   anew then. Packs that cannot be read are named below the list.
2. **The model as it is.** Choose a skin to look at. The lists open with a click: bones, surfaces, shaders and their packs, other files.
3. **Fighter.** Choose whose skeleton and combat the model gets. The tool proposes one; the text below says what this skeleton has
   and what it cannot do. Then press **Convert and try**. This writes nothing.
4. **Bones.** Which bone goes where. Yellow lines are worth a look. Point at a line and the view marks both bones; choose another
   target if one is wrong. If the tool finds no bone for a limb, the list is there before the conversion: **Bones by hand**.
5. **Fit.** Size and sliders: 1 takes the proportions of the fighter, 0 keeps those of the model. Press **Apply** after a change,
   **Start over** to forget all changes, **Keep** to use the same bones and fit for all models on this skeleton. What was kept comes
   back with **Start over**; to forget it, delete the file that the page then names under **Bones**.
6. **Try it.** Choose an animation. The buttons above switch between **Original**, **Skeletons** (both side by side, bones that belong
   together in one colour), **Result** and **Compare** (your model beside the original character in the same move).
   **Picture of all steps** and **Report** show the rest.
7. **Checks.** Green fits, yellow is worth a look, red does not fit. **Try all animations** takes about a minute.
8. **Export.** Writes four files: `kyle_rots.pk3`, `kyle_rots_preview.png`, `kyle_rots_skeletons.png` and `kyle_rots_report.txt`.

For several models, tick the boxes in the list, choose a fighter for each or one for all at the bottom right and press **Export ...
models**. Whatever you changed for a model above is used for it.

## On the command line

The same steps, in `tools/rots`:

    python rots.py port list    JA "jedi_*"                      the models, and why some cannot be ported
    python rots.py port show    JA kyle -o FOLDER                the model as it is, with a picture
    python rots.py port targets GAME JA kyle                     the skeletons, their fighters, and how well the model goes with each
    python rots.py port map     GAME JA kyle --class Anakin      which bone goes where
    python rots.py port preview GAME JA kyle --class Anakin -o FOLDER       pictures, checks and report, no model
    python rots.py port export  GAME JA kyle --class Anakin -o FOLDER       the finished pack
    python rots.py port again   GAME JA FOLDER/kyle_rots.pk3 -o FOLDER      once more with the same settings

Several models with a fighter each:

    python rots.py port export GAME JA kyle=Anakin jan=Serra marr_ja=Vader -o FOLDER

The fighters are `Anakin`, `Obiwan`, `OldObiwan`, `Dooku`, `Mace`, `CinDrallig`, `Vader`, `Serra`, `Yoda` and `Grievous`; NicJK adds
`AnakinDark` (Anakin with lightning instead of stun, as late in the story), `CinDralligDark` (the same for Cin Drallig) and `Chancellor`. A line that
begins with `PROBLEM` names a pack or a file that cannot be read; the others are used as usual.

| If | then |
|---|---|
| a bone is wrong | `--bone rhand=wrist_R_g` |
| a limb is twisted | `--turn rhand=0,15,0` (degrees) |
| shoulders, arms, hips ... look too narrow or too wide | `--fit shoulders=0.5` (1 = like the fighter, 0 = like the model) |
| the model is too small or too large | `--size 1.05` |
| a cape should follow the fighter's cape, or should not | `--cape NAME_OF_THE_SURFACE`, `--cape off` (Vader, Dooku, Ben Kenobi and Yoda have one) |
| the face moves badly | `--no-face` |
| you want the same corrections for other models | `--save-profile DIR` with `map`, later `--profile DIR` |
| the model is in another folder | `--add FOLDER_OR_PACK` |
| the pack should not need the pack of the original model | `--copy-textures` |
| you want another name | `--name NAME`, and `--title "Name for players"`; a name that a model, an NPC or a file of the installation has is refused |
| the bot or NPC should have another blade | `--saber NAME --blade green` (a hilt of the original keeps its colour) |
| all animations should be tried | `--all-clips` |

## Into the game

1. Copy the `.pk3` into the folder where your other packs are. Keep the pack of the original model: the textures are read from it.
2. In the console: `model kyle_rots`, then `kill`. A new model waits for the next life.
3. Look at a run, an attack and a fall. How to fight: [PLAYING](PLAYING.md).

The computer can play it too: `addbot "ROTS kyle"` (or the menu of bots), `npc spawn kyle_rots` for an enemy, `npc spawn kyle_rots_ally`
for a friend.

The model fights by the rules of the fighter that you chose and holds his hilts, or those named with
`--saber NAME` (a saber that you have installed). Without `rots.dat`, here or on the server, you see the
ordinary model with the moves of Jedi Academy. With `rots.dat` but without the skeleton the game shows some other model: install all
that `rots.py native` writes. The game has room for 48 fighters with an original body: the 22 originals and 26 of yours.

**How big it is.** The tool brings every model to the height of the fighters, so a tall character looks small at first. Give it a line in
`modelscale.cfg`: `NAME_rots` with (scale of the original model) x (its height) / (height of the copy). The size counts for the picture, the
blade, hits and steps alike, and for NPCs too, unless their `.npc` file has a `scale`. Dooku's class (1.04) and Vader's (1.1) bring
a size of their own, as in the original; both are multiplied.

## What the report says

`yes` was tested for this model, `look` is worth a look, `NO` does not fit, and `open` is what the tool cannot know: it does not start
the game, and of the parts that can go through each other it measures only the forearms and hands against the trunk, not robes, hair and
legs. The checks play about 30 animations of the fighter, one or more of every kind: running, attacks, combinations, blocks, Force, both
sides of a saber lock, grabs and finishers, falls, entry and victory. The report names the kinds that the fighter does not have.

A model that does not fit is not written unless you say so (`--accept`, or the box above **Export**).

## What it cannot do

* Models need arms, legs and a head on bones: no ships, droids on wheels or animals.
* Hair and skirts move with the nearest bone; they have no movement of their own.
* Vader and Grievous do not move the face. Grievous' skeleton also lacks the jaw, the eyes, the collar bones, the toes and three
  fingers. `port targets GAME` lists what each skeleton has.
* Paired moves are tried with one model at a time. Whether two of them touch in the right place is something to look at in the game.
* A result is made for NicJK. Other versions of Jedi Academy cannot show it.
