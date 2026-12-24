# File formats of Revenge of the Sith (Xbox)

What `tools/rots` reads, as found out from the files of the disc and from the program that reads them. All numbers are
little-endian. The readers in `tools/rots/rots_core` are the reference; this page tells how the parts belong together.

Every fact here was checked by reading all files of that kind to the last byte, unless the text says otherwise.

| Files | Reader | Holds |
|---|---|---|
| `res_<level>.pak`, `res_<level>_segNN.pak` | `pak.py` | archives, 41 and 85 of them |
| `.msh` | `msh.py` | meshes with bones, skin weights and materials |
| `.bnm` | `bnm.py` | animations |
| `.ban` | `ban.py` | which animations belong to a body |
| `.xbl_gat`, capsules, collision shapes | `attach.py` | attachment points, hit capsules, the length of a blade |
| `.stx` | `stx.py` | textures |
| `gameinfo\bonename.txt` | `bnm.py`, `BoneNames` | names of the bones |
| `a_<class>.csv`, `r_<class>.csv`, `b_<class>.csv` | `tables.py` | attacks, reactions, hits on the body |
| `default.xbe` | `xbe/` | the moves: sequences, links, conditions, frame code |

The same name always means the same bytes in every archive, except for stale pointers in animations and one camera file.

## Space and time

* Left-handed, Y up, +Z forward, +X is the character's right. Matrices are for row vectors: `v' = v * M`, translation in the
  last row.
* To Jedi Academy: `(x, y, z) -> (-x, -z, y) * 0.858`. This is a mirror, so every triangle has to be turned round and
  rotations are changed as matrices. 0.858 makes Anakin's 74.6 units the 64 units of Jedi Academy's Kyle.
* The clock has 60 ticks a second. A clip lasts `(ticks - 1) / 60` seconds.

## Archives

A level archive begins with the version `0x000A0042`, the place of its image block, a string table, a list of folders and a
list of types. Then the entries follow one after the other, interrupted once by the image block. Each entry stores its own
offset in the file; that is how a reader notices that it has lost its way.

The bytes of a resource are in one of three places: behind the head of the entry, in the image block (animations and cameras,
stored as ready-made images of memory), or in a segment archive (large textures and level meshes). The head comment of `pak.py`
has every field.

## Meshes

Magic `0xF8C203A1`, then a version between `0x90012` and `0xA0042`; `msh.py` knows which fields each version has. Every array has
two numbers in front, capacity and count; every text has its length with the final zero.

* A file holds models, a model holds meshes and bones, a mesh holds one group for each material.
* A bone has a name, a parent (always an earlier bone, -1 = none) and a 4x3 matrix: the **inverse of its place in the rest pose**.
* A group has its own vertex layout. Eleven bytes tell where position, normal, colour, texture coordinates, weights and bone
  numbers stand; `0xFF` = not there.
* Triangles come in lists or strips. Every run of triangles has its own list of bones, and the bone numbers in the vertices
  count shader registers: divided by 3 they are places in that list.
* The mesh `Shadow_Xbox` is only for the shadow. There are no detail levels.
* Some `.msh` names hold a short stub without the magic; `is_mesh` tells.

74 meshes have 33 different lists of bones, none longer than 72. All human fighters stand in the same rest pose and share their
animations; Serra, Yoda and Grievous have their own proportions.

## Animations

A `.bnm` file has a head of `0x80` bytes (see `bnm.py`), a table of tracks and up to six auxiliary tracks.

* **Track 0 is `origin`**, the way of the character over the ground: x, z and heading only. **Track 1** is the first bone, with
  the height and every other rotation. The remaining tracks are single bones, found by their number in `bonename.txt`, where
  empty lines do not count and names that come twice do.
* Rotations are quaternions. x, y and z are stored within a range of the track, w follows from them; there are eleven codecs from
  2 to 18 bytes a key. Positions lie within a box that the head gives.
* The place of an ordinary bone is an **offset to its rest place**, that of the first bone is the place itself.
* Between two keys rotations turn along the shorter way, positions go straight.
* The number at `0x24` is the time of the export, not a frame rate.
* Auxiliary tracks: 0 is where the partner of a paired move stands, 1 and 2 are the weapons in the right and left hand, 4 and 5
  those in the lower hands of Grievous. **The saber moves in the hand**: a hilt that is fixed to the wrist loses this motion.

The root mode (byte `0x2A`) tells what the engine adds: nothing for most clips, the lowest height of the body for "lock to
ground" and "remove translation", a curve for "leave translation". Height and curve are in the `.ban` record of the body.

### `.ban`

One record for each animation of a body, in the order of the numbers that the program uses. A record names the animation by a
hash of its name and the time of its export: `h = ((h << 5) + byte) mod 0x45AD` for each byte, then `h + 1`. The case of the
name matters. 23 of 15,750 records name an animation that is not on the disc.

## Textures

`STX`, a head of `0x104` bytes, then pixels: DXT1 (`0x40`), DXT5 (`0x52`, `0x62`) or 32 bits (`0x56`, `0x44`), the last two in the order
of the Xbox, where the bits of column and row alternate.

## Tables

Plain text with commas. `a_<class>.csv` has a line for each attack: damage, power, range, facing, momentum, flags.
`r_<class>.csv` has sets of rules that choose the reaction of a victim, `b_<class>.csv` the same for hits on objects and bodies.
A line that is not used by the program is kept and counts for nothing.

## The program

The moves are not in the data files. They are compiled into `default.xbe`, as functions that are called with different questions:
"which buttons begin you", "what do you do at frame 12", "what may follow". `xbe/` reads these functions and writes them as
instructions of a small machine; 1,497 sequences and 289 functions were read without a gap. The addresses in comments and logs are
those of the American version (MD5 `6460ef37862de3af364a0563a0a18c4e`); the reader refuses any other.

The result is `rots.dat`. Its layout is section 1 of `codemp/game/bg_rots.h`: a head, a directory and tables of records of fixed
size. The engine checks the version, the sizes and every index when it loads the file; the present version is 5, and a file of another version is refused
(build it again). Beside the ways of the body and the blades it has the way of the hips, for fighters in the air, and the places from which a move sends
something off. Such a place is a bone, or a point of the `.xbl_gat` of the body: Grievous' muzzle is `AttachmentPoint1` on his right wrist. `rots.dat` is made on the player's PC from
the player's copy of the game and belongs in no repository.

## Text files of NicJK

These are our own. `tools/rots` writes them, and they can be changed by hand.

**`rots.cfg`** in the folder of a player model makes the body a fighter. One key a line, `//` begins a comment:

| Key | Meaning |
|---|---|
| `name "Count Dooku"` | the name in menus |
| `class Dooku` | who he fights as: a class of `rots.dat`. It has nothing to do with how he looks |
| `hilts rots_dooku_red` | up to four sabers from `ext_data/sabers`, the right hand first |
| `standin jedi_hm` | the ordinary model for players and servers without `rots.dat` |
| `bone head head_dooku` | this body has its own copy of a bone in the shared skeleton |
| `cape ec_cape_01_g` | the body wears a cape on this bone and those below it: the cape's own animations play there |

**`clips.txt`** beside a `.gla` says where the original animations lie in it. `step 2` means two ticks (60 a second) from one frame to
the next. Then one clip a line: name, first frame, number of frames, length in ticks.

**`rots_logs/NAME.csv`**, written by `rots log NAME`: a line for each fighter and tick with place, direction, sequence, frame, health,
Force, target, open counter windows, active blades and limbs, saber lock, and keys. **`NAME_events.csv`** has a line for each blow
(`hit`, `blocked`) and for each bolt that reached a fighter (`shot`; the column `attack` then says `hits`, `turned aside`, `back`, `perfect` or
`super`).

**`rootmotion.cfg`** beside the `_humanoid.gla` of a character's Jedi Academy version: the way that an animation makes over the ground or
through the air, for the engine to move the player along. Any skeleton of its own can have one:

    rootmotion 1
    anim NAME SECONDS KEYS [ground] [up] [yaw] [physics] [reach UNITS]
    PART FORWARD LEFT UP YAW

One line for each key, as many as `KEYS` says. `PART` runs from 0, the start of the animation, to 1, its end, however long the game plays it.
`FORWARD`, `LEFT` and `UP` are units from the place at the start, `YAW` is in degrees to the left; between two keys the way is straight.
The words say what the way contains. `physics` marks an animation in which the game's own code moves the player (running, jumping):
the way is only information then. `reach` is the distance that Jedi Academy itself would cover. A way that is left in the bones is not
listed, so that nothing is moved twice.

**`rootway.txt`** beside it: the complete way of every clip as the original has it, tick for tick (60 a second), with the class of the clip.
The engine does not read it. It is there so that nothing of the original is lost, and for programs that need another division.

**`profiles/ja_moves.json`** in `tools/rots/rots_core`: which clip each move of Jedi Academy gets, for each set of bodies. `clip` is the
name, `from` and `to` cut it (in ticks of the original), `loop` and `back` play it round or backwards, `speed` changes its pace, `steps` puts
sounds under its steps, and `why` says how the choice was made. Three more say who carries the player: `physics` (the game's own code), `lifted`
(the frames are free of the height of the leap) and `way` (the way stays in the bones). `own` lists the clips that are added under their own names. `python -m rots_core.ja_choose` makes the file again.

**`profiles/ja_bones.json`**: which bones of the original belong to which bone of Jedi Academy's humanoid, written for the left side: the right
side is the same with `R`. `joints` gives the places of the joints, `turns` the turns of the body, `limbs` arms and legs, `fingers` the three
fingers of the humanoid, `weights` where the skin of every original bone goes, `regions` the parts that can be cut off.

**`profiles/port_parts.json` and `port_checks.json`**: how the porting tool knows a bone by its name and place, and which moves of each fighter
its checks play.

**`port.json`** in every ported model: how it was made, so that `rots.py port again` can repeat it. `source` (name, pack, SHA-256 of the
model, skeleton), `class`, `skeleton`, `settings` (everything the user changed), `mapping` (each bone with its target, how sure that is and why),
`facts` (size, angles that were taken out of the pose), `checks`, `files`.

## Not known

* Track head +0, two words of a mesh, and the last word of a run of triangles. Nothing depends on them.
* Why the partner tracks of four pairs of clips do not fit each other.
* 23 `.ban` records without an animation.
