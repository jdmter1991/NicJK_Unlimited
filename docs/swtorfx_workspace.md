# The workspace for SWTOR effects and abilities

A local web page to find, read, collect and pack the effects of *Star Wars: The Old Republic*, and to read what its abilities show at what
time. It works on the user's own installation and shows what [the native effects](swtorfx.md) are made from. It is Python with numpy and Pillow, as the
rest of `tools/swtorfx`, and plain JavaScript modules without anything to build.

The repository holds the program only. What it reads and what it makes stays in a private folder on the same PC.

## Starting it

```
set PYTHONPATH=tools
python -m swtorfx.workspace --work <private folder>
```

It prints `READY <address>` and opens that address in the browser. The first start makes the catalogue, which takes about a minute; later ones take
about a second. `--port N` takes a certain port (0 = any free one, without it the first free one of 8830 to 8849), `--no-open` opens no browser,
`--rebuild` makes the catalogue anew, and `--with-parent` ends with the program that started it. Ctrl+C ends it. A private folder has one workspace
at a time; a second one says so and ends.

## The private folder

It holds `workspace.json`. Paths in it start at its own folder or are complete. Only `index` is needed; each other entry that is missing switches one
thing off, and the page's Status says which.

| Entry | What it is | What works with it |
|---|---|---|
| `format` | 1 | |
| `index` | the index of `python -m swtorfx.corpus build --keep` | everything |
| `problems` | SQLite with all effects compiled (`g`: key, path, packed text) and what could not be read (`problem`: key, code, part, field, value) | compile problems, conditions, textures of arcs, projectors and lights |
| `draws` | tables of `swfx_tool` runs over all effects, with `*` | "drew nothing" and "over a limit", with their date |
| `abilities` | one JSON object a line: `meta`, `abl` (ability), `epp` (appearance), `pack` (list of abilities and who has it) | the area Abilities, classes, NPCs |
| `styles` | the shown names of classes and disciplines | names in place of record names |
| `users` | table of scenes, scripts and objects that name an effect | scenes and objects |
| `maps` | folders with extracted maps | where an effect is placed |
| `loose` | folders with `.fxspec` files that are not in the archives | they are found and packed as well |
| `assets` | the `Assets` folder of the game | packages; whether a file is there |
| `durasteel` | the folder of Durasteel Studio | not needed any more: the sounds are decoded here |
| `tool` | `swfx_tool.exe` | the test run of a package, and the view |
| `ability_tool` | `{"cwd": .., "command": [.., "{id}", ..]}`: a program that prints the record of an ability as JSON | what an ability shows at what time, drafts |

`rules` and `abilities_folder` have the repository's own `codemp/game/bg_expforce.c` and `assets/japro/ext_data/forceabilities` as their default.

It writes to two places in that folder: `cache/workspace` (can be deleted at any time) and `library` (collections, saved views, drafts and packages: the
user's own work). Nothing in the library is deleted by the page: a collection, a view or a draft that is removed goes to a folder `removed` beside it,
and so does a copy of a draft that is saved again and of a collection from which something is taken out. A new collection or view never takes the place
of one with the same name. Of a package the one before is kept as `<name>.old`.

## What the page shows

**Effects.** The search takes words of the path, of the name inside the file, or a key, and filters such as `class:`, `discipline:`, `npc:`, `ability:`, `map:`, `bone:`,
`material:`, `model:`, `sound:`, `part:`, `use:`, `only:` and `status:`; "What can be typed here" lists them, a minus takes away. The filters `material:`, `model:` and
`sound:` also find effects that use such a file through another one that they start. An opened effect has these tabs:

| Tab | |
|---|---|
| Overview | what it is used for and who says so, what is wrong with it, the file and its build |
| View | the effect in motion, see below |
| Parts | each part with its beginning, its end, its place and what it shows; conditions and parameters |
| Files it needs | the tree of files through particles and further effects. Each line says how the file was found: as written, by a rule, or not at all |
| Who names it | effects, particles, abilities, scenes, objects and maps |
| Fields | the fields as the game has them, as a list or as the original text |
| Compiled | the text that the engine reads |

A mark for its use is filled when a record, an object or a map says so, and only outlined when it follows from words of a name or a path. Findings of a run over all
effects carry the date of that run: they say what the engine did at that time. "Drew nothing" is only said of an effect that has a part which shows something, not of one with
sounds alone.

**Abilities.** The record of an ability is read from the installed game when it is opened: about 10 to 20 seconds the first time (longer when the computer is busy), then from the
cache until another build of the game is installed. "What is shown when" puts its appearances on a time line: animations, effects, projectiles and sounds, each with the event that starts it. A time that is not
in the record but worked out, such as the hit of a projectile at a given distance, is marked with "?". Many abilities begin with another animation for each
weapon, in which the same note comes at another time: the page takes the one without a condition, names the times of the others, and marks the time with
"?" as well. When the times in an animation are not known, it says that. "Rules" has cost, times, range and target, the lists that hold the
ability, and other records of the same name, because the game often has several. The formula for damage and healing is not in the client.

**The view.** `swfx_tool` computes the effect with the engine's own code, and the page draws the result by the rules of the game's client: sprites, arcs, ribbons, models,
lights and projectors on the ground. It has play and pause, single steps, a time line, five speeds, points of view, the places on the figures (those that the effect asked for in
yellow), each part alone or left out, the numbers of what is drawn, the sounds to listen to, and the pictures and models that it is made of. "The stage" sets distance, height, the pose of the caster, parameters, when the
effect is stopped, and the number that everything random comes from: the same number gives the same picture.

What only the file says is shown as it is: a projectile whose way the game gives stays where the file leaves it. With "Carry it along" the page moves it in a straight line, and
the picture then has the mark "Test: the way comes from this page, not from the effect". Trails behind a lit blade are left out, as in the game, and the page says how many.

It is not a picture of the game: there is no glow, no map with its light, no skins, no projector on a figure, and the figure of 1.9 m does not move. "What is not as in the game"
on the page says so too.

**An ability in motion** ("View" of an ability) plays its effects at the times of its record. Times that were worked out have a "?" and can be changed, effects can be left out, and
projectiles fly with the speed of the record, with the same mark. What depends on a condition is shown as if it were true. The figures do not play the animations.

**Compare** puts up to four effects beside each other, with one clock and one camera.

**Draft a power** fills an `.ability` file ([Expanded Force powers](features/EXPANDED_FORCE_POWERS.md)) with what the record says and names what is open. The keys, their
ranges and their rules are read from `bg_expforce.c` each time, so a new key is known at once. Whether the values fit together is said by the game's own `CheckAbility`, which
the page reads and runs on the draft (`check.py`). Damage and healing are never taken from the source. A draft with
open values is saved as `.ability.txt`, which the game does not read. An effect of the draft that the game does not have is named. The last word has `expforce validate` in the game.

**Collections** hold effects and abilities, with a short name and a note for each. They can be made from a search, for example all abilities of a class. The file
holds paths, keys and hashes; when the game has another version of an effect, the collection says so.

## Packages

"Make a package" packs an effect, an ability, a collection, or everything that a search for effects or abilities finds (so a class or a discipline), with
`swtorfx.pack` in a process of its own. Every file is in it once. Then

1. each picture is opened and each file that the package's lists, materials, sounds and short names speak of is looked for,
2. each effect is run with `swfx_tool`, and what it draws must have a material, a model or a picture in the package,
3. the written `.pk3` is opened again and each file compared with what was packed.

A package that is not whole is not put into the library. What the *game* does not have is no fault of the package: a file is listed as missing, an effect that
an ability names as left out. When the installed game is not the one that the catalogue was made from, the package holds what is installed, and a remark says
which effects differ. An effect that `swfx_tool` cannot run is a remark, too. The manifest beside the package has the origin and the hash of every effect and
file, the build of the game, the commit, and the hashes of the programs that made it (`code`: `tools/swtorfx/*.py` and `export.py`; `tool`: `swfx_tool`), because
they may have changes that are not committed. The sound lists alone take most of a minute to read.

A package holds data of the game. It is for the user's own PC and must not be published. The page copies nothing into a game folder. The game reads
only one `ext_data/swtorfx.cfg`, so a package without short names has none: it would hide those of another package.

## Safety

The server listens on 127.0.0.1 only. Its address has a new random key at each start, which becomes a cookie of the page and leaves the address. Each request
needs that cookie and the right `Host`; each change needs the page's own `Origin` and `application/json`. Files are only served from a fixed list, and names of collections, views,
drafts and packages are letters, digits and `_`. The page may load nothing from elsewhere and run no code but its own files. Text of the game is only ever set as text. The programs
that it starts are named in `workspace.json`, never in a request; the number of an ability is digits only.

## Files

| File | |
|---|---|
| `config.py`, `jobs.py`, `server.py` | `workspace.json`; long work, one at a time, with progress and a stop, which never outlives the server; the guard and the addresses |
| `catalog.py` | makes `cache/workspace/workspace.sqlite` out of the index and the other sources, and searches in it |
| `effect.py`, `ability.py`, `draft.py`, `check.py` | an effect; a record and its times; a draft; the rules of the game for it |
| `scene.py` | the view: runs of `swfx_tool`, pictures, models and sounds. What it makes stands in `cache/workspace/view`, the runs up to 512 MB |
| `library.py`, `export.py` | collections and views; packages |
| `web/` | the page; `draw.js` draws a moment with WebGL 2, `view.js` has the clock, the parts and the settings |

An effect can be linked to by its key: `#effect=<16 digits>`, an ability by its number: `#ability=<number>`.

## Tests

```
set PYTHONPATH=tools
python -m unittest discover -s tools/swtorfx/tests -p "test_workspace*.py"
python tools/swtorfx/tests/workspace_page.py
```

They need nothing of the game: they make up a small world in a temporary folder. With `SWFX_TOOL=<swfx_tool.exe>` the export is also tried with the real
tool. The second command clicks through the page in an installed Edge or Chrome.

## Not there yet

The figures of the view do not play the animations of an ability, and an effect as converted for the game cannot be put beside the original by itself: both come from the same
code, so a difference could only be in the renderer.
