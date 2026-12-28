# Per-model animation remapping (per-model-anims-config.cfg)

The same move can play a different animation depending on the player model,
chosen by a text file you can edit without recompiling. Example: a Sith model
stands in the strong-style stance and uses the strong-style kata, while a Jedi
model with the same saber style keeps the normal ones.

It is on by default (`g_permodelanims 1` on the server, `cg_permodelanims 1` on the
client; set 0 to turn it off). Nothing changes for a model the cfg does not name. A
line whose animset file, animation or skeleton cannot be found prints a yellow
warning, and that model plays its normal (vanilla) animations.

## Independent humanoids

A humanoid animation set is a folder with a GLA that has the humanoid bones, and the `animation.cfg` (and
`animevents.cfg`) that belongs to it:

```
models/players/_humanoid/          stock Jedi Academy (the fallback for every model)
models/players/_humanoid_nicjk/    NicJK's own: stock + Niksata's custom frames        (japro-assets.pk3)
models/players/_humanoid_vader/    MovieDuels' Vader, _humanoid_luke, _humanoid_pal... (zz_md_humanoids.pk3)
models/players/_humanoid_<body>/   a SWTOR body type retargeted to the JA skeleton     (Durasteel Studio)
```

Assign a humanoid in `per-model-anims-config.cfg` using the model folder name.

```
skeleton  MODEL  models/players/_humanoid_vader/_humanoid
skeleton  MODEL  models/players/rots_humanoid_SET/_humanoid  skin SKIN
```

- `MODEL` is the model's folder name, or `name*` for every model whose name starts with it. An exact name wins
  over a pattern; among equals the last line wins. The server, every client and the renderer pick the same line.
- The model is then drawn with that GLA, and every animation comes from the `animation.cfg` next to it: loops at
  their own speed, other moves stretched to this game's length, so gameplay timing does not change. Remap lines
  (`MODEL FROM TO [fit|free|timing]`) and `animset` lines still apply on top, when the animset's GLA is that one.
- Each humanoid in use has its own table (up to 112 at once); models that share one share its table. Adding a
  humanoid is adding a folder and a line: no engine change.
- Use the second form for one skin of an integrated ROTS humanoid. Replace `SET` with the moveset name
  and `SKIN` with the skin name. Omit `skin SKIN` to apply the moveset to all skins. A model shares a
  single GLA. Other skins use the original JA frames at the start of that file. This cannot select two
  different skeleton files for skins of one model.
- If the GLA is missing (the pk3 is not installed), the line is passed over with a yellow note and the model
  keeps the skeleton its model file names, normally the stock humanoid. A GLA with other bones is refused the
  same way.

### ROTS movesets on the JA skeleton

The `rots_humanoid_` folders in the standard archive carry timing markers for the selected moves.
The optional `_body` variants fit the original proportions of Yoda and Grievous. Use the regular
folders for JA-sized models. Explicit model remaps can override the packaged defaults.

Desann and Tavion keep their JA ready stances. All sets use JA Staff, and only Serra and Grievous
use custom Dual moves. Runs stay on JA except for Yoda, Serra and Grievous. Directional flips play
as full-body moves. If a separate torso attack starts in midair, the legs switch to an upright
airborne pose so a partial flip cannot twist the character. Jump physics still come from JA.

`zz_md_humanoids.pk3` is built from MovieDuels' MD_Assets2.pk3 with `tools/animremap/build_md_humanoids.py`
(MovieDuels' own `_humanoid` folder is left out: it would replace the stock one).

## Setup

1. The file ships loose in `GameData/nicjk/`, next to the game DLLs and `modelscale.cfg` (repo:
   `assets/nicjk/per-model-anims-config.cfg`). Edit it there with any text editor. The engine reads these two files
   from the folder before any pk3 copy, so an older `japro-assets.pk3` that still carries them does not hide your
   edits.
   Remove the `//` in front of the lines you want (the file explains the format).
2. Both switches are on by default (`g_permodelanims 1`, `cg_permodelanims 1`).
3. `cg_permodelanims 2` = on, plus a console line every time a player's animation
   starts, with the frames really shown and "(remapped)" when they are not the
   stock ones - the quickest way to check what a model plays.
4. After editing: `animremap_reload` (server console / rcon) and
   `cg_animremap_reload` (client), or change map. `animremap_list` and
   `cg_animremap_list` show what is loaded and which clients are remapped.

Line format: `model[/skin]  ANIMATION  REPLACEMENT  [fit|free|timing]`

* `fit` (default): the replacement is stretched or squeezed to the original's
  length. Gameplay timing is exactly unchanged.
* `free`: the replacement plays at its own speed; gameplay timing unchanged.
  Meant for looping stances, idles and runs.
* `timing`: the replacement plays at its own speed and the move also lasts as
  long as the replacement in gameplay. This changes combat timing.

`BOTH_A2_* BOTH_A3_*` maps a whole group by prefix. `MODEL * SET:*` gives a model every animation of an animset that has a game
animation's name (loops at their own speed, other moves keep this game's length, unless a mode is given). `*` as the model means every
model. A model can ship its own `models/players/<model>/per-model-anims-config.cfg` (lines
without the model column); the central file overrides it.

When a model is first seen, the console prints every remap with both lengths and
warns when they differ, e.g.

    AnimRemap: desann/default: BOTH_A2_SPECIAL -> BOTH_A3_SPECIAL (fit): lengths differ, 2800 ms vs 2450 ms, shown over 2793 ms; gameplay timing unchanged

## Design

### What the game does today

Pmove (shared by server and client) picks an animation number (`BOTH_*`) for
every move, e.g. `saberMoveData[LS_A_T2B].animToUse`. The number goes into
`ps->torsoAnim` / `legsAnim` and over the network. Each skeleton has a table,
`bgAllAnims[i].anims`, from its `animation.cfg`, saying which `.gla` frames an
animation number plays and for how long. Move timers (`torsoTimer`, saber move
length) come from that table. Every player model on the stock humanoid skeleton
shares one table (index 0), and dozens of places in the game code test
`localAnimIndex == 0` / `> 1` to mean "humanoid".

### Options considered

1. **Change the animation number** (remap in `PM_SetAnim`). Stock clients would
   see the new animation, but every check of the form `torsoAnim == BOTH_x`
   (saber move logic, knockdowns, rolls, bot AI in `ai_main.c`) would change
   behaviour, and client and server would have to agree exactly. Rejected:
   changes gameplay and breaks bots.
2. **Give remapped models their own animation table index** (`localAnimIndex`).
   Clean data-wise, but about 40 places treat any index other than 0 as
   "not humanoid" (broken limbs, ragdoll, nonHumanoid pmove, saber code), in
   files other sessions are editing. Rejected: too invasive.
3. **Remap only where frames are put on the model** (chosen). Animation numbers,
   pmove, timers, bots and network stay exactly as they are. A per-model copy
   of the humanoid table, with the entry for animation A holding B's frames, is
   used only in the client's drawing (`CG_SetLerpFrameAnimation`, model reset,
   anim-event loop ranges) and the server's Ghoul2 posing (`G_UpdateClientAnims`,
   which saber traces hit). Only the `timing` mode also hands pmove a table with
   B's length, on both server and client prediction.

### Where the cfg lives

Both: one central `GameData/nicjk/per-model-anims-config.cfg` keyed by model (like
`modelscale.cfg`) and an optional per-model file inside the model's folder so a
model pk3 can carry its own. Central lines win, model/skin beats model beats `*`.
The example ships in `docs/` and not in the nicjk assets pk3, because a pk3 copy
would hide the user's loose file.

### Server and client agreement

* `fit` and `free` never touch pmove, so prediction cannot disagree. A client
  without the cfg, or with `cg_permodelanims 0`, or a stock client, simply sees the
  original animations and plays exactly the same game.
* `timing` changes pmove on the server when `g_permodelanims 1`. The client uses
  the same table for prediction only when the server's `g_permodelanims` (sent in
  serverinfo) is on and the client has the same cfg. If the files differ, or for
  stock clients, the server corrects the client's prediction during those moves
  (a small snap), as with any server-side gameplay change. Ship the cfg in a pk3
  if you use `timing` on a public server.
* The server always remaps with its own file; the client's file only decides
  what that client draws.

### Limits

* Only the humanoid skeleton (`_humanoid`) and real clients (players and bots)
  are remapped; NPCs and custom skeletons keep their animations.
* Facial (head) animations and death ragdoll setup use the original table.
* Up to 64 different model/skin combinations with remaps at once, each with a visual
  table and an optional movement table. Additional combinations fall back to normal animations with a console warning.
* `fit` rounds the per-frame time to whole milliseconds, so the shown length can
  differ from the original by a few ms (the log shows the shown length); the
  gameplay timer is untouched.

## Recommended: one shared humanoid with extra animations

Every model keeps the one shared `models/players/_humanoid/_humanoid.gla`; new
animations are appended to it once, and `per-model-anims-config.cfg` picks per model which
animation each move plays. Because the server and every client have the same
file, the server's hit model can be posed with the remapped frames (saber hits
follow what is drawn), stock clients see the model with its normal animations,
and corpses, faces and ragdolls only ever get valid frames.

1. Build the combined GLA with `tools/animremap/gla_build.py BUILDFILE` (see
   `tools/animremap/example_build.txt`): `base` the current shared humanoid,
   `from` any GLA with the humanoid bones (any bone order), `anim NAME NEW_NAME`
   or `frames FIRST COUNT NEW_NAME`, `out humanoid.gla added.cfg [full.cfg]`.
   Base frames keep their numbers; the bone data is shared, so only new poses
   add size. Limit: 65535 frames in total (NicJK's humanoid uses 48591).
2. Ship the new `_humanoid.gla` and `added.cfg` in a pk3 that every player has.
3. In per-model-anims-config.cfg:

        animset ext  models/players/_humanoid/_humanoid.gla  models/players/_humanoid/added.cfg  0
        kyle    BOTH_SABERFAST_STANCE  ext:DOOKU_FAST_STANCE  free
        desann  BOTH_VICTORY_FAST      ext:VADER_VICTORY_FAST

   Or pass a third `out` file to get a full animation.cfg in which added
   animations named like game animations replace them for every model.

`docs/NICJK_HUMANOID_FRAMES.md` maps what is in NicJK's current humanoid
(stock, SJE pack, the custom merges, the Yoda attacks) and which frames its
animation.cfg uses.

## A model's own animations (its own GLA)

Goal: as in single player, a model can carry its own animation file, so one
model really has different moves from another, while unconfigured models keep
the normal ones.

### What multiplayer does today

* A `.glm` names its GLA in its header (`animName`), and Ghoul2 loads that GLA
  for the model, on the client and on the server.
* Both the client (`CG_RegisterClientModelname`, cg_players.c) and the server
  (`SetupGameGhoul2Model`, g_client.c) **replace a player model with Kyle if its
  GLA path does not contain `players/_humanoid/`**. That check is the "not
  possible in MP" part. A GLA *inside* that folder is accepted: the user's
  Darth Talon pk3 already ships `models/players/_humanoid/talon_face.gla`.
* Whatever the GLA, the animation table is found from the GLA's folder, so
  every GLA in `players/_humanoid/` uses `_humanoid/animation.cfg` (table 0).
  A model's own GLA therefore has to keep the humanoid frame numbers.
* The server poses players with Kyle's model unless `d_perPlayerGhoul2` is on
  (a cheat cvar, off), so saber hits follow `_humanoid.gla` motion, not the
  model's own GLA.
* Animation tables other than 0 are treated as "not humanoid" in about 40
  places (broken limbs, ragdoll, `pm->nonHumanoid`, saber code in w_saber.c and
  bg_pmove.c), so giving a model its own table index is not an option without
  touching all of them.

### Options (both 1 and 2 are implemented)

1. **Separate GLA with its own animation.cfg** - the single-player and
   MovieDuels convention, e.g. `models/players/_humanoid_dooku/_humanoid.gla`
   with `animation.cfg` and `animevents.cfg` next to it. With `cg_permodelanims 1`
   (client) / `g_permodelanims 1` (server) such a model is accepted instead of being
   replaced by Kyle when its GLA has exactly the humanoid bones (names and
   parents, read from the file) and an animation.cfg. The game keeps treating it
   as humanoid (table 0, so pmove, bots, broken limbs, saber code are
   unchanged); it is drawn with its own table: one-shot moves keep this game's
   length (fit), loops play at their own speed. Its animevents.cfg is read
   against its own frames. Its animation.cfg is read by name with NicJK's own
   reader (MovieDuels' files are 72 KB, more than the stock 60 KB loader takes),
   so single-player-only names are skipped and the few multiplayer animations
   the file lacks fall back to its BOTH_STAND1 (both are listed in the console).
   Remap lines still work on top (a replacement then comes from the model's own
   table). A client without the feature (or a stock client) shows Kyle, as
   before. The server poses Kyle for saber hits unless `d_perPlayerGhoul2` is on.
   **Any model on any such skeleton, from the cfg:** `skeleton MODEL GLA`
   (e.g. `skeleton kyle models/players/_humanoid_vader/_humanoid`) makes the
   renderer load that GLA for the model instead of the one in its `.glm`
   header (rd-common/tr_animremap_gla.h, called where every renderer loads a
   `.glm`: rd-vulkan, rd-vanilla, rd-rend2 and rd-dedicated). From then on it
   is the same as a model that names the GLA itself. Models are cached, so a
   changed line applies after `vid_restart` or a restart. A client whose
   renderer is not NicJK's, or with `cg_permodelanims 0`, shows the model as usual.
2. **Model's own GLA = humanoid frames + extra frames appended**. The
   GLA sits in `models/players/_humanoid/` (accepted everywhere, like Talon),
   frames 0..21375 are byte-identical to `_humanoid.gla`, so the stock
   animation.cfg, the server, bots and stock clients work unchanged on it.
   `animset` lines name the appended frames, and remaps point moves at them for
   that model only. Shown only where the entity's Ghoul2 model really uses the
   GLA (checked with `G2API_GetGLAName`); a client without the model or the
   server's Kyle use the normal frames, so nothing ever plays frames a GLA
   does not have.
3. **One bigger shared `_humanoid.gla`** with every model's extra frames
   appended (what MB2 does). Same code as option 2 (animsets point at the one
   GLA). Drawbacks: it replaces a base asset for everybody, the file grows with
   every model's moves, all clients need that pk3 (pure servers: a large
   download), and a mod replacing `_humanoid.gla` itself conflicts. Fine for a
   closed server pack; option 2 is better for per-model pk3s.

### Cost

* Memory: Ghoul2 keeps a whole GLA in memory, once per file name (it is copied
  at load, `R_LoadMDXA`). `_humanoid.gla` is 11.8 MB; a model's own GLA is that
  plus its extra frames (the test one with two cinematics: 18.7 MB). Each extra
  GLA in use costs that much on every client that draws the model. The
  dedicated server does not load it (it poses Kyle).
* Load time: reading the file from the pk3 when the model is first seen.
* Frame limit: animation tables store frame numbers as 16 bits, so a GLA can
  have at most 65535 frames (humanoid uses 21376, MovieDuels' Dooku 54612).
* MovieDuels' GLAs are 26-27 MB each (Dooku 26.6 MB, Yoda 26.9 MB).
* `MAX_ANIM_EVENTS` was raised from 300 to 512 per block: Yoda's
  animevents.cfg has 350, and going over the limit ends the map with an error.
  Client memory for event tables grows from about 1.2 MB to 2 MB.

### Building one

`tools/animremap/gla_append.py OUT.gla INTERNAL_NAME BASE.gla EXTRA.gla ...`
appends the frames of GLAs with the same skeleton (checked: same 53 bones,
same parents) and prints each one's frame offset. Sources can be read straight
from a pk3 (`file.pk3::path/in/pk3.gla`). Then point the model's `.glm` header
(`animName`, 64 bytes at offset 72) at the new GLA, e.g. with a hex editor or
by re-exporting the model, and add an `per-model-anims-config.cfg` to the model folder:

    animset sour  models/players/_humanoid/_sith.gla  models/players/_humanoid_t1_sour/animation.cfg  33406
    BOTH_SABERFAST_STANCE  sour:BOTH_CIN_10  free

The base game's cinematic GLAs (`_humanoid_kor2`, `_humanoid_yavin1b`, ...)
have the humanoid skeleton and named animation.cfg files, so they work as
sources; note that most cinematic sequences move the whole body away from the
player's origin (root motion), which looks wrong for a stance or taunt.

### SWTOR's moves on the humanoid skeleton

Durasteel Studio (Animations tab, "JKA native, every NicJK move") retargets every
move of the SWTOR-skeleton NicJK player export (each style's stance and swings,
specials, rolls, acrobatics, force moves, deaths) onto the game's 53 humanoid
bones and writes two packages into base:

* `zz_humanoid_swtor.pk3` - `models/players/_humanoid_swtor/_humanoid.gla`: the
  game's `_humanoid.gla` with every frame kept and SWTOR's frames appended, and
  an `animation.cfg` whose moves point at them. Option 1 above: a model on it
  (`skeleton jedi_hm models/players/_humanoid_swtor/_humanoid`, or a `.glm`
  naming it) stays humanoid for the game and is drawn with SWTOR's moves. Its
  animation.cfg says `nicjk-timing: own`: the model's one-shot moves also last
  as long as SWTOR's in gameplay (decided from the model's name, so the server
  and clients agree), and Tavion's swings use the whole body while running -
  as on SWTOR's own skeleton. Not `kyle`: the server poses every player with
  Kyle's model, so a line for him changes everyone's server-side saber poses.
  The saber hands follow SWTOR's weapon bones, so the blades lie as there.
* `zz_humanoid_swtor_replacer.pk3` (optional) - the same as
  `models/players/_humanoid/_humanoid.gla`, with an `animation.cfg` in which
  every replaced move has exactly the game's frame count, loop and rate (its
  SWTOR frames resampled to them). Basejka: frames 0..21375 keep their values,
  every timer is unchanged, so it works with any client or server; every model
  on the humanoid plays SWTOR's moves.

Not carried over: the moves SWTOR plays with the hilt in the other hand (the
game's saber stays on the right hand - their own SWTOR variation is used), the
NicJK-only named animations, and the variations beyond the one picked.

### Seen while testing

When a player changed model while standing still (same animation number), the
new model showed its bind pose (T-pose) until the next animation change; the
client does not set the animation on the new Ghoul2 instance until then. It
happened with remaps off too; not checked whether stock JA does the same.
`cg_animremap_reload` resets it.

## Code

* `codemp/game/bg_animremap.c/.h` - parser, per-model tables, lookups (new).
* `codemp/game/g_client.c` - remembers each client's model, poses the server
  model with the remapped table, `G_AnimRemap_Pmove` for `timing`.
* `codemp/game/g_active.c` - pmove table (one line).
* `codemp/cgame/cg_players.c` - drawing uses the remapped table.
* `codemp/cgame/cg_predict.c` - prediction table for `timing`.
* `codemp/game/g_svcmds.c`, `codemp/cgame/cg_consolecmds.c` - list/reload.
* `codemp/game/bg_panimate.c` - remaps are cleared with the anim sets.
* `tools/animremap/gla_append.py` - appends whole GLAs (same bone order only).
* `tools/animremap/gla_build.py` + `example_build.txt` - picks named animations
  or frame ranges from any humanoid-bone GLA into one GLA (bones matched by name).
* `codemp/rd-common/tr_animremap_gla.h` + one line in each renderer's `.glm`
  loader (rd-vulkan, rd-vanilla, rd-rend2, rd-dedicated) - `skeleton` lines.
* `codemp/game/bg_public.h` - `MAX_ANIM_EVENTS` 300 -> 512.
