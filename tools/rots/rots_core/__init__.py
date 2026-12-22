"""rots_core - reads the Xbox version of "Star Wars Episode III: Revenge of the Sith" (2005).

The package only ever READS the game folder of the person who runs it. It contains no game data, and nothing it extracts
belongs into this repository.

  game      the game folder as one big folder of resources (all archives together)
  pak       level archives and their segment archives
  msh       meshes with their skeletons          skeleton  bones, rest pose, posing
  bnm       animations                           ban       which animation a body may play
  attach    attachment points, collision shapes  stx       textures
  tables    combat tables                        coords    the game's axes and units in Jedi Academy's
  ghoul2    Jedi Academy's skeletons and models  native    the original characters as Jedi Academy models

Python 3.9 or newer and numpy are all it needs.
"""
VERSION = '0.1'
