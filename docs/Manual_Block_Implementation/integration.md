# Adding a saber system: using the Manual Block Button

A new saber system gets the button without any input, network or menu work of its own:

1. **Policy.** In `BG_SaberBlockInputPolicy()` return `SABER_BLOCK_INPUT_SHARED` for it (the default), or
   `SABER_BLOCK_INPUT_NATIVE` if it reproduces a game with its own block ([native-block.md](native-block.md)).
2. **Movement.** If the system has its own pmove, call `BG_ManualBlockCmd( ps, &cmd )` before it reads the
   command (as `PmoveSingle` and the JK2 1.02 path do) and `PM_ManualBlockStance()` with the other animations.
   This gives it the held state (`ps->userInt3`), the "no attacks, walking pace" rule and the guard pose.
3. **Block decision.** In the system's server-side function that decides whether a saber hit is blocked, return
   "blocked" when `self->client->ps.userInt3` is set (saber hits only, not projectiles) and block points remain,
   unless the system has no saber to block with, is staggered or attacking; then hand the outcome to
   `G_ManualBlockReact( attacker, defender, hitpoint, damage )` from its hit code, so points, the synced knockaway and
   bounce and the guard break are the same in every system.
4. **Bots.** Bots already fight with the block whenever `g_manualBlock` is on (read, block, riposte, back off when
   low on points); nothing more is needed unless the system's bots decide blocks differently.
5. **Test.** With the button off the system must behave exactly as before; with it on, held and released, in
   dedicated and listen servers, with bots (the bot report, `bot_profileEval 1`, prints the block counters).

Do not add a key, a button bit, a cvar or a menu entry per system: they are shared.
