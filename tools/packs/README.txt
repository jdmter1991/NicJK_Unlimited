NicJK Pack Builder
==================

Some options of NicJK are grey: the fighters of Revenge of the Sith, and the Force powers with the effects of The Old Republic.
They need parts of these two games. NicJK does not include them. If you have the games, this program makes the packages from
your own copies, on your own computer:

  You have                                                    You get, in GameData\nicjk
  Star Wars Episode III: Revenge of the Sith for the Xbox,    zz_rots_anims.pk3, zz_rots_models.pk3,
  American version: the disc image (.iso) or its files        zz_rots_humanoids.pk3
  Star Wars: The Old Republic, installed                      zz_swtorfx_all.pk3

With one of the games you get its options. For everything you need both.

What to do (Windows)
  1. Install Python 3.9 or newer from https://www.python.org/downloads/ and tick "Add python.exe to PATH" in its installer.
  2. Double-click NicJK_Pack_Builder.bat. If numpy, Pillow or zstandard (free parts of Python) are missing, it asks before it installs them.
  3. It looks for both games. If it does not find one, drag its folder or its .iso into the window and press Enter.
  4. Wait. About 6 GB of free space are needed while it works.
  5. Start NicJK. The options are open.

Linux, macOS: python3 nicjk_packs.py --rots PLACE --swtor FOLDER    (numpy, Pillow and, before Python 3.14, zstandard must be installed)
All choices:  python nicjk_packs.py --help

Good to know
  * The games are only read. Nothing in their folders is changed.
  * An .iso is not unpacked as a whole; the files that are needed are taken out and removed again afterwards.
  * It stops with a reason when something is wrong. Packages that you have already stay as they are until new ones are ready.
  * A server and its players need the same packages of Revenge of the Sith.
  * The fighters can hold finer hilts from a saber package that you have:  --hilts "...\package.pk3"
  * Your own Jedi Academy models with the original fighting: rots\rots.py port --help

The packages contain parts of the two games. They are for you alone. Do not upload them or give them to others.
The program itself is free software (GNU GPL version 2), like NicJK. NicJK is not connected with the makers of these games.
