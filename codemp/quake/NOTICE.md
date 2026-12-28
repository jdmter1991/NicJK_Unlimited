# Quake compatibility layer

This component integrates an optional server-side interpreter with NicJK. It does not contain any game program, maps, graphics or sound data. The game files are supplied by each local installation.

Files in `physics/` are adapted from [QuakeSpasm 0.97.1 development sources](https://github.com/sezero/quakespasm/tree/45ceb518f0f87c7c3bf141e5c6fb8d22d8251f9f/Quake), commit 45ceb518f0f87c7c3bf141e5c6fb8d22d8251f9f. See the copyright and GPL version 2 or later notices in those files and [the GPL](../../LICENSE.txt). The surrounding NicJK integration is GPL version 2. The generated progdefs.q1 layout is part of the same upstream source release.

On 2026-12-27 the server physics, world hulls, monster movement and player acceleration code from sv_phys.c, world.c, sv_move.c and the movement portion of sv_user.c were adapted for a C++ namespace, a bounded host and NicJK input. The original socket, command parser, loader, filesystem and render code are excluded. The host supplies model lookup, memory, physics callbacks, command filtering, deterministic random numbers, party collision and visibility. Physics constants come from server.h, world.h and bspfile.h. pr_comp.h and progdefs.q1 define the binary interface. The interpreter, asset bridge and session support are maintained here.

