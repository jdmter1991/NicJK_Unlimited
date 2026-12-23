# Where the knowledge comes from

Everything in this branch is written for NicJK and has NicJK's licence, the GNU GPL version 2. No code, text or data of the game or of the projects
below was copied into it.

| Source | What it was used for | Licence |
|---|---|---|
| The user's own copy of *Star Wars Episode III: Revenge of the Sith* (Xbox, 2005, LucasArts and The Collective) | the files themselves: the formats were worked out from the bytes, the rules of the fight from the program `default.xbe` | the game's; nothing of it is here, and nothing made from it may be passed on |
| [SWROTS-PC](https://github.com/jedijosh920/SWROTS-PC), a port that runs the original program on a PC | running the original to measure it; its documentation and source, for facts | GPL-3, so no code of it is here |
| Slayer Engine Toolkit | its source, for facts about the file formats | none given, so no code of it is here |
| The game's printed and online guides | which moves a player knows, and how they are called | texts of their authors; only facts were used |
| NicJK, OpenJK and Raven's released source | everything about Jedi Academy: `.glm`, `.gla`, `animation.cfg`, the game's code | GPL-2 |
| Durasteel Studio | none of its code is here. Its module for these tools starts `rots.py` as a program of its own | its owner's |

## How sure is a rule?

The original has no source to read. A rule counts as known when the program was read **and** a recording of the running original agrees, or when
every place that uses it was read. The rest is listed in [COMBAT](COMBAT.md) under "What NicJK decides itself", and in [ACCEPTANCE](ACCEPTANCE.md)
every line names its evidence.

`tools/rots` reads the moves from `default.xbe` anew on every PC. It expects the program of the American version (NTSC-U, MD5
`6460ef37862de3af364a0563a0a18c4e`). Other versions have not been tried.
