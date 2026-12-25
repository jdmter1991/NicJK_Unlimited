# The fighters on Jedi Academy's skeleton

`rots.py ja` makes models named `rots_*_ja`: the same bodies on Jedi Academy's skeleton, fighting and moving with Jedi Academy's own
rules. Their animations come from the original where it has a fitting one. This page says how to make them, which animation a move gets and
why, how to correct the bones, who moves the player over the ground, and how large the box around small and tall characters is.

## Making them

    python tools/rots/rots.py ja GAME JA -o FOLDER
    python tools/rots/rots.py ja GAME JA -o FOLDER --body yoda --body mace

`GAME` is the folder with the files of the disc, `JA` the base folder of Jedi Academy with `assets0.pk3` to `assets3.pk3`. All 15 bodies on
their 10 skeletons take about twelve minutes and 200 MB; one fighter about one minute. In the window (`rots.py serve GAME --ja JA --open`):
the tab "Characters" shows a body on this skeleton with the button "Jedi Academy", and "Export for NicJK" makes the ones you choose. "Stop" ends
an export.

| Option | Meaning |
|---|---|
| `--body BODY` | only this body and the skeleton of its fighter; may be given several times |
| `--set SET` | only the skeleton with its moves, without a body, for a model of Jedi Academy; see [Sets for any model](#sets-for-any-model). May be given several times |
| `--nicjk PACK` | NicJK's `japro-assets.pk3`, for climbing ledges. Without the option it is looked for beside `JA` |
| `--map PATH` | your own mapping of the bones, see below |
| `--no-lod` | only the finest level of detail |

If `japro-assets.pk3` is not found, the export says so and goes on: the fighters then do not hold on to ledges.

### What lies where

| File in `FOLDER` | Contents |
|---|---|
| `models/players/rots_NAME_ja/` | the body, its textures and sounds |
| `models/players/_humanoid_rots_SET/` | the skeleton with all animations; `rootmotion.cfg`; `clips.txt` lists the clips and their first frames |
| `models/weapons2/`, `ext_data/sabers/` | the hilts, the same as those of the fighters on the original skeletons |
| `ext_data/npcs/rots_NAME_ja.npc` | `npc spawn rots_NAME_ja` is an enemy, `npc spawn rots_NAME_ja_ally` a friend |
| `scripts/rots_NAME_ja.bot` | `addbot "JA Yoda"`; the names of the original fighters begin with "ROTS", so both can be there |
| `rots_source.json` beside each body, skeleton and hilt | which files of the game it was made from, their SHA-256, the version of the tool, the options |

`native` and `dat` write the same record (`rots_source.json`, `rots_dat_source.json`). Pack the contents of `FOLDER` as described in
[START](START.md).

## Which animation a move gets

A skeleton has all 21,376 frames of Jedi Academy and behind them the clips of the original. `animation.cfg` says for every move which frames
it takes. What was chosen, and why, stands in `profiles/ja_moves.json`; `python -m rots_core.ja_choose GAME JA` writes that file.

* **Strokes, parries and what follows them** are chosen by measuring. The way of the blade in Jedi Academy is compared with every piece of
  every fitting clip. The fighter's own clips come first, then those of related fighters. A piece whose blade is more than 42 units away on
  average is no match.
* **The Chancellor** has a set that names its strokes (`strokes` in `ja_moves.json`): only those of his moves on the original skeleton count,
  Jedi Academy's strong styles prefer his strong ones (`strong`), and the overhead blow of these styles is the delayed smash (`fixed`).
  All other moves are those of Cin Drallig's set.
* **The Jedi whom only the computer plays** have a set each: `knight`, `sentinel` (jdsniper), `padawan`, `brute`. They have few strokes of
  their own, which come first in all styles (`few`); what is missing is Anakin's or Obi-Wan's, as in the original.
* Which of NicJK's characters uses which set stands in `assets/nicjk/per-model-anims-config.cfg`. The sets themselves are not part of NicJK.
* **Everything else** (standing, walking, jumps, Force powers, falls, deaths) is named in a table in `ja_choose.py`.
* **Length.** Jedi Academy decides how long a move takes, and that stays so. A piece may be slowed down to 1.7 times or pressed to half of
  its length; otherwise the move keeps Jedi Academy's frames.

274 to 369 moves of each fighter come from the original. The rest are Jedi Academy's frames, fitted to him as follows.

* **Between two strokes** (`BOTH_T1_BR__L` and the like), into the first and out of the last one, Jedi Academy's frames would begin and end in
  other poses than the strokes beside them. They get the difference to the pose before them at their beginning and to the one after them at
  their end, both faded over the length (`ja_blend.py`). Feet go to their new place and are lifted if it is far, one after the other when both have
  far to go. A knee keeps its angle against the foot below it. The body stays as near to the floor as the two strokes and Jedi Academy's
  own frames are; between two strokes that are cut out of leaps it stays in the air.
* **Getting up** begins as the fighter lies after his fall. His limbs are on the way of Jedi Academy after a quarter of the move; the side to
  which he lies changes more slowly.
* **On the floor** nobody lies deeper than 3 units, an arm 4. The body is lifted for trunk, head and legs; an arm that is too deep is bent. Poses of two
  pictures that were cut out of a leap are put down until their lowest part is on the floor; those in which the fighter is head over heels are
  not taken (`ja_floor.py`). Robes and capes are not counted, so a hem may lie deeper.
* **Footsteps** are heard where the feet come down in the clip.
* **NicJK's own moves:** the stances of Tavion and Desann, the guard of the block button and Yoda's special attack take the moves that this
  fighter has for them. The five for ledges are the frames in `japro-assets.pk3`. Yoda and Grievous do not have them: the engine
  hangs everybody up as high as a grown man, and their hands would be far from the edge.

### What stays Jedi Academy's, and why

| Moves | Reason |
|---|---|
| crouching, turning on the spot, running backwards | the original has no such clips |
| running along walls, holding on to them, flips off a wall | the same |
| strokes with a double-bladed saber | nobody in the original has one |
| rolls, except those of Yoda, Serra and Grievous | the dodges of the others last half as long as a roll |
| saber lock | Jedi Academy sets its frames by number, and the other one may be an ordinary character: the blades would not touch |
| absorb, protect, mind trick, meditating, bowing, guns, fists | not in the original |
| falls and get-ups of Grievous | people's clips put his long arms through the floor; his own fall with its get-up lasts 1.5 seconds, Jedi Academy needs 2.8 |
| the finishing stab of Grievous | made for shorter arms |
| the end of Force drain | 0.5 seconds for 1.3; joined to the clip before it |

### Capes

Jedi Academy's skeleton has no bones for cloth. Two bones that move nothing there (`ltail`, `rtail`) carry the two halves of a cape. Where
the original has an animation of the cape for a clip, they follow it. In all other clips and in Jedi Academy's own frames the cape hangs,
swings back when the fighter runs, and stays outside the legs and mostly above the floor. This costs no frames.

* Two stiff halves do not show folds. On average the cloth is 3 to 4 units away from the original's.
* If the fighter crouches or lies, a stiff half cannot fall over him: it stands out behind, and in one frame of a hundred its hem dips into the
  floor.
* With two sabers or a double-bladed one (Jedi Academy's own strokes) a half can jump to another place between two strokes.
* The two bones belong to the legs. If legs and torso play different animations, the cape follows the legs.
* Yoda's robe is no cape: it follows hips and thighs.

## Sets for any model

A set is one folder `_humanoid_rots_SET` with the moves of one fighter. Any humanoid model of Jedi Academy can use it by a line in
`per-model-anims-config.cfg`:

    skeleton kyle models/players/_humanoid_rots_obi/_humanoid

| Set | Moves of | Proportions |
|---|---|---|
| `anakin`, `obi`, `obiold`, `dooku`, `mace`, `cin`, `vader` | that fighter | a human's |
| `serra_people`, `yoda_people` | Serra Keto, Yoda | a human's: for models of Jedi Academy |
| `serra`, `yoda`, `grievous` | Serra Keto, Yoda, Grievous | the original's own: for the bodies `rots_*_ja`. Grievous' moves exist only for himself |

A stroke is chosen by how near its blade comes to Jedi Academy's stroke of the same direction, posture and hips counted in. **Yoda is the exception**
(`"unique"` in `profiles/ja_moves.json`): all 35 strokes are his own leaps, however far from Jedi Academy's, and they carry the player over
the ground. On a human's joints the way over the ground and the height of the hips are fitted, the height of the flight is Yoda's own.

### Seeing them beside Jedi Academy's

**The poses are those of the original.** Strokes, stances, parries and all other moves that come from a clip are the clip, joint by joint (measured: about one
degree, the rounding of the file). Only the following is touched. Moves of the lightsaber (`BOTH_A`, `S`, `R`, `T`) are looked after once more when a set is built:

* No stroke, wind-up or return holds the point of the blade in the ground. The original's thrust into the ground (`atk_gf`) lies only on
  Jedi Academy's own attack of that kind, `BOTH_STABDOWN` with its forms for two blades and the staff.
* A wind-up comes out of the stance within 0.22 seconds and a return goes back into it as quickly (`ja_blend.EASE`); the rest is the clip. Its time runs a
  little faster or slower towards the stroke, so that the speed is the same at the seam (`ja_blend.paced`); the poses stay.
* Where Jedi Academy's own wind-ups and transitions stand between strokes of the original, they are bent to them (`Joiner.flowing`).
* Where a joint changes its speed too suddenly, the pictures there are softened, no joint by more than 6 degrees (`Joiner.soften`).
  The weapon keeps the direction it has in the original.
* Strokes, wind-ups and returns are made from all 60 pictures a second of the original (`Fighter.fine`), because a quick blade turns by 50
  degrees and more in a thirtieth of a second. All other moves use every second picture.
* Who stands or goes and would drag the point of the blade over the floor holds the weapon up to 8 degrees flatter in the hand
  (`ja_floor.tilt_blades`). Hand, arm and body do not change.

**Striking on the move.** While somebody runs, Jedi Academy plays the stroke on the upper body only and the legs run straight on. Strokes of the original turn the
hips much further than Jedi Academy's do, which would wring the waist. `hips.cfg` beside the skeleton says for every frame where the hips look; beyond
45 degrees the legs turn with the stroke, by up to 60 degrees away from the view, as they do when somebody runs sideways (`BG_RootMotion_LegsTurn`). Yoda's strokes are leaps: they
are always made with the whole body and make their own way (`whole` in `rootmotion.cfg`). So are single strokes that turn the hips by more than 120 degrees, as Jedi
Academy does it with its own spins.

    showcase NAME        (console, with cheats; `showcase` alone ends it)

plays the moves listed in `showcase/NAME.txt` on several NPCs side by side, each one a second time slowly, and prints how far everybody came.
The words of such a file are explained at the top of `codemp/game/g_showcase.c`.

## Which bone belongs to which

The bodies come with a table (`profiles/ja_bones.json`), so nothing has to be done here. If a bone looks wrong to you, change it for
yourself. The table and the skeletons of the original are never written.

**In the window:** tab "Characters", choose a body, the button "Jedi Academy", then "Which bones belong together". The first list says from which
bone of the game a bone of Jedi Academy takes its turns, the second where the skin of each bone of the game goes. The number is how sure the tool is on its own; the mouse
over a line shows the reason and marks the bones in the view. "Apply" makes the figure anew, "Start over" goes back to the table (then "Keep" writes that over what was kept before), "Keep" writes
`ja_map_SET.json` into the folder of the export. The next export into that folder uses it.

**With commands:**

    python tools/rots/rots.py map GAME yoda                   what the tool finds on its own and where that differs from the table
    python tools/rots/rots.py map GAME yoda --all -o FOLDER   every bone; writes the proposal as ja_map_yoda.json
    python tools/rots/rots.py ja GAME JA -o OUT --body yoda --map FOLDER

The file:

    {"version": 1, "set": "yoda",
     "drives": {"cranium": "head_g", "lower_lumbar": ["spine1_g", "spine2_g"]},
     "follows": {"ec_cape_01_g": "swinging", "neck_g": "thoracic"}}

* `drives`: a bone of Jedi Academy and the one of the game whose turns it takes. The two lowest bones of the back can take the turn between two.
* `follows`: a bone of the game and where its skin goes: to a bone of Jedi Academy or to one of the rules `waist`, `neck`, `upper_arm`, `forearm`,
  `thigh`, `knee_pad`, `skirt`, `cape`, `swinging`.
* What is not named stays as in the table. A name that does not exist is refused with a message.

The proposal reads names, the tree and the places of the bones in the rest pose. It is sure where names and places say the same. For all 15 bodies it
arrives at the table that comes with the tool. The least sure are Grievous' collar bones and forearms, which he does not have as people do.

**Limits.** The table can only connect bones that exist. Jedi Academy's skeleton has three fingers for each hand and no toes that bend, and its
face does not move in the clips of the original, so the finer motion of fingers, faces and cloth is lost here. The versions on the original
skeletons keep it.
`ja_moves.json` was chosen with the table that comes with the tool; another mapping changes poses, not the choice of the clips.

## Who moves the player

Jedi Academy's animations stand on the spot; the game's code moves the player. The original does it the other way round: the
animation takes the fighter along. If nothing followed, his feet would slide over the floor, or he would jump back at the end of a lunge.
So every way is made by exactly one of three: by the bones, by the new code, or by Jedi Academy's old code.

A clip is measured first and belongs to one of four classes (`ja_root.classify`):

| Class | What the clip does |
|---|---|
| place | stays within 4 units |
| bones | leaves and comes back by itself |
| controller | ends somewhere else |
| hybrid | the same, and leaves the ground |

What a move of Jedi Academy does with its clip stands in `profiles/ja_moves.json`, one line for each move:

| Word | Who makes the way | For |
|---|---|---|
| none | the new code, over the ground; a flight stays in the bones | strokes that are a real lunge, kicks, katas, rolls |
| `lifted` | the new code, the height too | moves in which Jedi Academy lifts the player: the jump attack |
| `physics` | nobody or Jedi Academy: the way is in the file only for information | running and jumping; strokes that are no lunge; victory poses that go farther than 48 units |
| `way: turn` | the new code, over the ground; height and turns stay in the bones | the dead |
| `way: home` | the bones, and they glide back before the end | pain and the gestures of the Force (push, pull, grip, lightning, drain, heal and the like); getting up with the Force, short victory poses |

The game holds get-ups, victory poses and taunts by setting their timer anew in every frame. So nobody can tell how far they are, and no way over the
ground can go with them.

`Chooser.stays` decides for strokes. The player goes along if the way is 24 units or longer and the move is an attack or the way into or
out of one, or if it is 6 units or longer and the feet slide less with the way than without it (`ja_root.slip`). Jedi Academy's own feet
slide too, 7 units in a typical stroke. A blocked blow is no lunge.

No way turns a player: his view would turn with him.

**The dead.** The deaths of the original go 26 to 173 units, those of Jedi Academy stay where they are. So a death has a way over the ground like a
lunge (only `ground`): the box goes along with the body, stops at a wall and falls over an edge. The height and the turning of the body
stay in the bones.

## rootmotion.cfg

The file lies beside the skeleton: `models/players/_humanoid_rots_obi/rootmotion.cfg`. Any skeleton of its own can have one, not only these
fighters. Without the file nothing changes, whatever the settings are.

    rootmotion 1
    joined
    anim BOTH_FORCELEAP2_T__B_ 1.333 34 ground up reach 281
    0.0000 0.00 0.00 0.00 0.0
    ...
    1.0000 138.40 12.02 0.00 0.0

* `joined` in a line of its own: the moves of a stroke begin exactly as the one before ends. The client then blends them into each other for
  30 ms at most instead of 100, which would hold the body up at every seam.
* `whole` in a line of its own: wind-ups, strokes and transitions are made with the legs and make their own way, also while a movement key is held.
* `whole NAME`: only this stroke is made with the legs, because it turns right around; the movement keys go on moving him.
* `anim NAME SECONDS KEYS words`: an animation of Jedi Academy, the length of the original, the number of lines that follow.
* Words: `ground`, `up`, `yaw` say what the way contains; `physics`: nobody makes it; `reach UNITS`: how far Jedi Academy's code takes the
  player in this move (0: he stays), for `g_rootMotion 2`. A second number is the height that he reaches there.
* A key: part of the animation from 0 to 1, forward, left, up in units, turn to the left in degrees. All are measured from the place and the
  direction at the start. Between two keys the way is straight.
* `//` begins a comment. An animation with mistakes or a name that the game does not know is left out.
* Not listed means: the way is in the bones, or there is none.

`map_restart` or a new map reads the files again. `rootway.txt` beside it has the complete way of every clip for people who look for
mistakes; the game does not read it.

## In the game

`bg_rootmotion.c` reads the file and measures steps; it keeps no state of a player. `PM_RootMotion` (`bg_pmove.c`) runs on the server and
in the client's prediction with the same numbers. It looks at which part of the animation `legsTimer` had reached before and after this
command, so the frame rate, `sv_fps` and `pmove_fixed` make no difference to a way.

* **Beside his own speed:** each step is a movement of its own and never becomes a part of the player's velocity. When the animation ends or is cut
  off, the way ends too and nobody slides on. A jump pad, a push or a blow works as in Jedi Academy; what his own speed does in the direction of
  the way is not made twice.
* **Walls, steps, slopes:** Jedi Academy's own collision code does the rest.
* **Flights:** the way owns the height only while it rises, and until his head hits a roof. Then the player falls by the way or by gravity, whichever
  is faster, until he stands on the ground. Landing at the height of the take-off does no damage. Jedi Academy starts the jump attack in the
  air and the original on the ground: if the clip rises late, he comes down first and leaps then.
* **Edges:** without ground under him he falls and flies on as fast as the way was, but not faster than he runs.
* **It ends** with the animation, in a saber lock, on a vehicle, when somebody holds him or grips him, and while a blow throws
  him back (the way of a death goes on). In water he swims.
* **Held poses:** taunts, victory poses and getting up are held by a timer that the game sets anew in every frame. No way is made there, so
  these animations must keep theirs in the bones.
* **Keys:** whoever presses a movement key during a stroke walks as in Jedi Academy; the way is for a player who stands. In rolls, katas and
  the lunge the game itself writes the keys, so the way goes on.
* **Races** never use it.

Players, bots and computer-controlled characters are treated alike. A client learns from the server that its own player has such ways: `rm` in
the player's settings (`ClientUserinfoChanged`), a number made from the text of the server's file, and the 12th number of `njkx` in the server's settings holds `g_rootMotion`. So a server without the
files, or an older one, is predicted correctly too: nobody makes a way. If the client's file is another one than the server's, his own moves
stutter and the console says so once: everybody needs the same export.

Under the JK2 1.02 saber system (`g_jk2_102sabersystem`) nobody makes a way, as with `g_rootMotion 0`.

### g_rootMotion

Some moves take the player along in Jedi Academy as well: the jump attack, the rolls, the lunge out of a crouch, the katas. The original's ways are
shorter or longer than those. The host decides:

| Value | Meaning |
|---|---|
| 0 | off: only Jedi Academy's code moves players. Feet slide in long strokes |
| 1 | the way of the original (default) |
| 2 | only in the moves named above, stretched to the distance of Jedi Academy; in all others the player stays where Jedi Academy leaves him, so that nobody gains reach. Feet slide in long strokes. The dead go their way |

The setting can be changed while the game runs. It never adds one way to the other.

## Box and eyes

Jedi Academy gives every player a box of 30 x 30 x 64 units and eyes near its top. Yoda is 29 units high, Grievous 74. The third column of
`modelscale.cfg` (server, beside the game's libraries) sets the height of the box and of the eyes without changing the size of the model:

    rots_yoda_ja        1.0   0.5
    rots_grievous_ja    1.0   1.15

`rots.py ja` prints the lines that a model needs (`"box"` in `ja_moves.json`); NicJK's own `modelscale.cfg` has these two. A file without the
third column works as before. The number counts for the server and for the prediction (`ps.standheight`, `ps.crouchheight`). It is not used in races, by Tribes
classes, with the JK2 1.02 saber system or for the original bodies (`rots_yoda` without `_ja`), which have their own.

A hit has to cross the box first and then the model. So a part of the body outside the box cannot be hit: a blade that Grievous holds high,
or Yoda at the top of a flight that is in the bones. The width stays 30 units for everybody.

Computer-controlled characters take the height of their box from `height` and `crouchheight` of their `.npc` file, not from this column. The
export writes them there from the same number. Their eyes stay 36 units above the middle as in Jedi Academy.
