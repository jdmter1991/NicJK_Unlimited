Install japro-assets.pk3 in GameData/nicjk. The default build includes the JA and NicJK cast extensions, eight SWTOR body rigs and 14 ROTS movesets with two additional body variants. Use per-model-anims-config.cfg or JA_AnimForge to select them. You can play with these humanoids and fallback effects without generating any additional packs.

### Optional local content

1. Close the game. Install Python 3.9 or later and run GameData/nicjk/tools/NicJK_Pack_Builder.bat. It asks before installing numpy, Pillow and (before Python 3.14) zstandard.
2. The builder checks saved locations, Steam libraries, common installations and nearby game files. For each missing game, drag in the requested path or press Enter to skip that game.
3. For SWTOR, select its installation or Assets folder containing swtor_*.tor. The builder writes swtorefx.pk3 with visual effects, icons and sounds.
4. For Revenge of the Sith, select the US Xbox ISO or an extracted folder with default.xbe and pak. The builder writes rots-assets.pk3 with native fighter models, sabers, animations and rules. Use matching native content on clients and servers.

Keep generated content private. The source games are read only. Use only material you are authorized to use. Back up older packs outside GameData before upgrading. In particular, retire optional-assets.pk3 and earlier standalone effects or native fighter packs once you verify their replacements.

From the tools directory on any platform, use python nicjk_packs.py (python3 on Unix). Use --swtor no or --rots no to skip a source, --again to rebuild existing packs, --work PATH for temporary storage, and --yes for unattended detection without prompting. Allow at least 6 GB for temporary storage. The builder saves source paths in nicjk_packs.json locally.
