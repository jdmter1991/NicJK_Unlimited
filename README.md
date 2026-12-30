# NicJK Unlimited

[![Build](https://github.com/jdmter1991/NicJK_Unlimited/actions/workflows/build.yml/badge.svg)](https://github.com/jdmter1991/NicJK_Unlimited/actions/workflows/build.yml)
[![License](https://img.shields.io/github/license/jdmter1991/NicJK_Unlimited.svg)](LICENSE.txt)

NicJK Unlimited is a Jedi Academy multiplayer client and dedicated server for very large maps and full servers of bots. It is a fork of [TaystJK](https://github.com/taysta/TaystJK), which is built on EternalJK, OpenJK and jaPRO, and it stays compatible with them: the same game files, the same servers, the same mods.

**[Download the latest build](https://github.com/jdmter1991/NicJK_Unlimited/releases/latest)**

What this fork adds on top of TaystJK:

- **Raised engine limits** for maps far larger than the stock game allows.
- **Faster collision on huge maps**, with built-in server and bot profiling to find what costs time.
- **A reworked bot AI** that fights with every saber move, uses the Force by the game's own rules, finds its way on maps without bot routes, and plays objectives.
- **The fighters of Revenge of the Sith**: 22 characters with the original skeletons, animations and saber combat of the Xbox game, for players, bots and NPCs, beside Jedi Academy's own combat. *Needs your own copy of that game.*
- **Expanded Force powers with SWTOR's own effects**: powers with a wheel, quick slots and keys of their own, for players, bots and NPCs, off by default. The standard build includes the effects and sounds.

See [docs/NICJK.md](docs/NICJK.md) for the details and measurements, and [docs/NICJK_BOTS.md](docs/NICJK_BOTS.md) for the bot settings.

## Getting started

You need a copy of Jedi Academy and its retail `base/assets0.pk3` through `base/assets3.pk3` files.

1. Download the [latest build](https://github.com/jdmter1991/NicJK_Unlimited/releases/latest) for your operating system and extract the whole archive into a writable directory.
2. Copy the game's `base` directory beside the executable or macOS app bundle, or point the game at an existing installation with `fs_cdPath`.
3. Launch the executable or app included in the archive.

The Vulkan renderer is the default. On a graphics card or driver without Vulkan support, start the game with `+set cl_renderer rd-nicjk` to use the OpenGL renderer instead.

The programs are `nicjk` (client) and `nicjkded` (dedicated server), settings are saved as `nicjk.cfg`, and the fork's own files live in a `nicjk` folder beside `base`.

**Coming from TaystJK or an earlier build of this fork?** Those used a `taystjk` folder. Copy your maps, mods and settings from `GameData/taystjk` into `GameData/nicjk` (and rename `taystjk.cfg` to `nicjk.cfg` if you want to keep your settings). Nothing is read from the old folder automatically.

### Builds

| Build | Status |
| --- | --- |
| Windows 64-bit | The main build. All development and testing happens on it. |
| Windows 32-bit, Linux, macOS (Intel and Apple silicon), Windows XP | Built automatically from the same source. They are not play-tested by this fork. |

### Maps

Large showcase maps are published as separate, optional PK3 downloads next to the builds, not inside them. Put a map's PK3 in your `base` or `nicjk` folder to use it.

## Multiplayer content

For full content, install both files from the same build in `GameData/nicjk` on clients and servers. Replace the old combined archive.

- `japro-assets.pk3` contains the core assets and original humanoids.
- `optional-assets.pk3` contains SWTOR visual effects, sounds, casting extensions and 14 ROTS movesets. Keep the filenames so the extended rigs load after the core.

Keep standalone copies of `zz_swtorfx_all.pk3`, sound patches and `zz_nicjk_rots_humanoids.pk3` outside the game directory. The [earlier data release](https://github.com/jdmter1991/NicJK_Unlimited/releases/tag/nicjk-data-20261229) supplies build inputs and a legacy combined archive.

Choose movesets in [JA_AnimForge](https://github.com/jdmter1991/JA_AnimForge) or assign them in [per-model-anims-config.cfg](docs/NICJK_ANIMREMAP.md). These animations use JA combat. The original Episode III fighter mode uses different skeletons and needs its own local packages. Keep `zz_rots_anims.pk3`, `zz_rots_models.pk3` and `zz_rots_humanoids.pk3` if you use that mode. Keep any MD packages referenced by other models.

### Making local packages

The pack builder reads the American Xbox disc image or extracted game files for *Revenge of the Sith*. It can also rebuild the SWTOR bank from your own installation for a custom build. Skip that step when using the integrated archive.

1. Install [Python](https://www.python.org/downloads/) 3.9 or newer, with "Add python.exe to PATH" ticked.
2. Open `GameData/nicjk/tools` and double-click `NicJK_Pack_Builder.bat`. It needs a few free parts of Python (numpy, Pillow and, before Python 3.14, zstandard) and asks before it installs them.
3. It looks for both games. If it does not find one, drag the folder or the `.iso` into its window. Press Enter to go on without it.
4. Wait until it says "Ready", then start NicJK. The packages are in `GameData/nicjk`.

On a PC with 8 logical processors and 16 GB of memory it took 17 minutes for Revenge of the Sith and 6 more for The Old Republic. It needs about 6 GB of free space while it works, and the finished packages take about 670 MB. The games are only read, never changed. On Linux and macOS: `python3 nicjk_packs.py --rots PLACE --swtor FOLDER`.

Use matching native fighter packages on the server and all clients. Keep locally generated packages private. How NicJK reads the games is described in [docs/rots](docs/rots/README.md) and [docs/swtorfx.md](docs/swtorfx.md).

## Documentation

Everything TaystJK documents applies here too: installation, server hosting, features and the console reference are on the [TaystJK documentation site](https://taysta.github.io/TaystJK/).

| Document | What it covers |
| --- | --- |
| [docs/NICJK.md](docs/NICJK.md) | What this fork changes in the engine and the server, and what was measured. |
| [docs/NICJK_BOTS.md](docs/NICJK_BOTS.md) | The bot AI: what the bots do, the `bot_features` switches, what works and what does not yet. |
| [docs/rots](docs/rots/README.md) | The fighters of Revenge of the Sith: how to play, how the combat works, your own models on the original skeletons, what was tested. |
| [docs/features/EXPANDED_FORCE_POWERS.md](docs/features/EXPANDED_FORCE_POWERS.md) | The expanded Force powers: server settings, keys, wheel and slots, how to write a power of your own, what was tested. |
| [docs/swtorfx.md](docs/swtorfx.md) | How SWTOR's effects are read and drawn, how to make a package from your own installation, what is known and what is assumed. |
| [docs/swtorfx_workspace.md](docs/swtorfx_workspace.md) | The browser workspace for looking up effects and abilities and for writing powers. |

## Branches

| Branch | Purpose |
| --- | --- |
| `NicJK_Unlimited` | The main branch. Releases are built from it. |
| `TaystJK_AI` | Archive of the earlier build of this fork ("TaystJK AI, improved bots"). Not developed further. |

## Building

The project uses CMake, exactly as TaystJK does. On Windows with Visual Studio 2022:

```
cmake -S . -B build -A x64 -DBuildPortableVersion=ON
cmake --build build --config Release
```

The default assets target needs Python 3.9 or newer. It downloads the two pinned add-ons once and checks their sizes and SHA-256 digests against [packs.json](tools/assets/packs.json). For an offline build, put both add-ons in one folder and pass `-DNICJK_CONTENT_DIR=/path/to/folder -DNICJK_DOWNLOAD_CONTENT=OFF` when configuring CMake. For a smaller development build with only the files in the source tree, pass `-DNICJK_FULL_ASSETS=OFF`.

The TaystJK [compilation guide](https://taysta.github.io/TaystJK/development/compiling/) covers the other platforms and the build options.

## Credits and sources

NicJK Unlimited stands on the work of many others. Thank you.

### The engine

| Project | What NicJK has from it | License |
| --- | --- | --- |
| [Jedi Academy](https://github.com/grayj/Jedi-Academy) source, Raven Software | The game's code | GPL-2.0 |
| [OpenJK](https://github.com/JACoders/OpenJK) | The engine that everything below is built on, and its rend2 renderer | GPL-2.0 |
| [jaPRO](https://github.com/videoP/jaPRO) | Game module features | GPL-2.0 |
| [EternalJK](https://github.com/eternalcodes/EternalJK) | Client and engine | GPL-2.0 |
| [EternalJK, JKSunny's fork](https://github.com/JKSunny/EternalJK) and [Quake3e](https://github.com/ec-/Quake3e) | The Vulkan renderer | GPL-2.0 |
| [TaystJK](https://github.com/taysta/TaystJK) | The project that NicJK is a fork of | GPL-2.0 |
| [DevoJK](https://github.com/DevoAG/DevoJK) by Devoted | GPU timing, the flare depth fix, and the DevoGI method for baked light | GPL-2.0 |
| [JK2MV](https://github.com/mvdevs/jk2mv) and its mvsdk | The Jedi Outcast 1.02 saber system | GPL-2.0 |
| [Open Jedi Project](https://github.com/OpenJediProject/OJP) | Ledge grabbing with its animations, and ideas for the campaign mode | GPL-2.0 |
| [Movie Battles II's OpenJK](https://github.com/MBII/OpenJK) | A fix in the Vulkan shader code | GPL-2.0 |
| [MikkTSpace](https://github.com/mmikk/MikkTSpace), [SMAA](https://github.com/iryoku/smaa), [IntegrateDFG](https://github.com/knarkowicz/IntegrateDFG) | Parts of rend2 | their own, in the files |
| SDL2, zlib, minizip, libpng, libjpeg, cJSON, mongoose, gsl-lite, discord-rpc, OpenAL Soft | Libraries | their own, in `lib` or the library's project |
| [Movie Duels](https://www.moddb.com/mods/movie-duels) | Saber animations of some characters | its authors' |

### World of Warcraft maps

| Source | Used for | License |
| --- | --- | --- |
| [wow.export](https://github.com/Kruithne/wow.export) | Exports the maps and models that NicJK's large-world code draws; NicJK's side of it is in [our fork](https://github.com/jdmter1991/wow.export-particle-efx-support) | MIT |
| [Open-Meteo](https://open-meteo.com/) | Real weather on these maps, asked over the internet by the host of such a map (`g_wowWeather`) | CC BY 4.0 |

### Revenge of the Sith

All code for it was written for NicJK. The formats and rules were worked out from a copy of the game that the author owns.

| Source | Used for | License |
| --- | --- | --- |
| *Star Wars Episode III: Revenge of the Sith* (The Collective, LucasArts, 2005) | Its files and its program | Not here in any part |
| [SWROTS-PC](https://github.com/jedijosh920/SWROTS-PC) by jedijosh920 | Running the original on a PC to measure it, and its documentation, for facts | GPL-3.0, so none of its code is here |
| [Slayer Engine Modding Toolkit](https://github.com/KitsuNeshKaa/SW-EPIII-TVG-Slayer-Engine-Modding-Toolkit) by KitsuNeshKaa | Facts about the file formats | None given, so none of its code is here |
| [Ghidra](https://github.com/NationalSecurityAgency/ghidra) | Reading the original program, as a second opinion beside our own reader | Apache-2.0, a tool only |
| The game's manual and [Prima's official guide](https://www.ogxbox.co.uk/media/com_eshop/attachments/Star_Wars_Episode_III_Revenge_of_the_Sith_Strategy_Guide_Book.pdf) | Controls and names of moves | Facts only |

More about it: [docs/rots/SOURCES.md](docs/rots/SOURCES.md).

### The Old Republic

All code for it was written for NicJK, except the table named below. Its list of sources with details is in [docs/swtorfx.md](docs/swtorfx.md).

| Source | Used for | License |
| --- | --- | --- |
| *Star Wars: The Old Republic* (BioWare, Broadsword) | Its files, read from the author's own installation | Not here in any part |
| [ww2ogg](https://github.com/hcs64/ww2ogg) by hcs64 | The table of codebooks for the game's sounds | BSD-3-Clause, licence beside the file |
| [Vorbis I specification](https://xiph.org/vorbis/doc/Vorbis_I_spec.html), Xiph.Org | Reading the sounds | Facts only |
| [lookup3](https://burtleburtle.net/bob/c/lookup3.c) by Bob Jenkins | The hash of the game's file names | Public domain |
| [Jedipedia](https://swtor.jedipedia.net/) | Looking up powers and file names | Facts only |
| [SWTOR Slicers](https://github.com/SWTOR-Slicers)' add-on for Blender | Facts about the file formats | GPL-3.0, so none of its code is here |
| PugTools and GomLib | Facts about the game's data | None given, so none of their code is here |
| Durasteel Studio by Mauii | Measuring and checking our own tools | Private; none of its code is here, and it is not needed |

The tools are written in [Python](https://www.python.org/) with [NumPy](https://numpy.org/), [Pillow](https://python-pillow.org/) and [zstandard](https://github.com/indygreg/python-zstandard).

## License

NicJK Unlimited is licensed under the GNU GPL v2, like the projects it is built on; see [LICENSE.txt](LICENSE.txt).

Star Wars, Jedi Academy, Revenge of the Sith and The Old Republic belong to their respective owners. This project is not affiliated with or endorsed by them, and it does not include the assets of these games.
