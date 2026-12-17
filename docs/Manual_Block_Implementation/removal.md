# Removed: MB2-style manual blocking

NicJK had an MB2-style blocking mode (`g_mb2manualblock`, with `g_mb2bpRegen`, `g_mb2bpRegenTime`,
`g_mb2pbZone`): block points shown in the cloak bar, perfect blocks, a manual block on attack + direction while
guarding with alt attack, and bot tactics for it. It is removed in full - its block resolution, its state, its
HUD, its cvars and its bot code. Nothing else used any of it.

The saber systems were not renumbered (they are separate settings, not a list). A config that still sets
`g_mb2manualblock` now sets an unknown cvar, which does nothing: the server runs its selected saber system with
its normal blocking. The jka_jk2_1.02 profile no longer lists it.

The Manual Block Button ([README.md](README.md)) replaces it as an optional input for every system.
