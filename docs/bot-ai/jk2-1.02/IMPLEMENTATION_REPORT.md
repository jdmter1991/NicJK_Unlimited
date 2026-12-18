# Implementation report

## What was built

A JK2 1.02 tactical layer for the bots, `Bot_JK2X` in `codemp/game/ai_main.c` (bot_features 67108864, on by default),
active only with the source-based 1.02 implementation (`g_jk2_102sabersystem 1`). Design:
[BEHAVIOR_DESIGN.md](BEHAVIOR_DESIGN.md); Manual Block use: [MANUAL_BLOCK_AI.md](MANUAL_BLOCK_AI.md); Force:
[FORCE_AI_DESIGN.md](FORCE_AI_DESIGN.md); research: [CHANNEL_VIDEO_ANALYSIS.md](CHANNEL_VIDEO_ANALYSIS.md); the
starting point: [EXISTING_AI_AUDIT.md](EXISTING_AI_AUDIT.md); results: [TEST_RESULTS.md](TEST_RESULTS.md).

## Files changed

- `codemp/game/ai_main.c`: `Bot_JK2X` and helpers (`BotJ2X_PickDir`, `_Opposite`, `_NonNeighbour`,
  `_IdleBlockAim`, `_Attack`, `_Face`), the switch `BOTF_JK2X`, the part bits in `bot_jk2Tactics` (512 up), the
  bot-report lines (`BOTEVAL jk2x ...`), the `developer 3` trace; the generic Manual Block logic skips bots with the
  layer under 1.02; `Bot_JK2Tactics`' guard stands aside while the layer runs a special; `bot_features` default
  113240575.
- `codemp/game/w_saber_jk2.c`: a held Manual Block records a 1.02 block (`jk2StatBlockTime`); every full hit records
  which block check said no (`jk2HitFail`, bot report).
- `docs/NICJK_BOTS.md`: the new switch and default.

Not changed: the 1.02 combat code, the Manual Block Button, the `jka_jk2_1.02` profile.

## Performance

The layer works on the bot's current enemy only (no scans of all clients; the existing back-attack and guard loops
are unchanged), uses at most three short traces per think for walls (circling, evasion), no allocations, and runs
at the existing bot think rate. 24-bot runs showed no errors; single slow bot thinks seen in the log occurred also
without the layer (map start).

## Notes for the user

- `bot_features` is a saved setting: a config that already stores 46131711 keeps it and does not get the layer;
  set `bot_features 113240575` (or add 67108864).
- `g_manualBlock` defaults to 0: the Manual Block Button is an optional, experimental option the host turns on (it is not saved). Bots use the button only when it is on.

## Remaining limitations

- Red ripostes and the per-opponent adaptation are implemented but did not trigger in the test runs.
- Rotational DFA, strafe-jump technique details, kicks and wall moves are not covered (no source described them; the
  1.02 kick input is unknown).
- Intersection blocks (blocking by crossing his swing) are not modelled: the effective counter pairs were in a
  forum article that could not be found.
- The A/B result against today's bots was not repeated with the final set.

## Round 2 (2026-12-18): blocking, ripostes, counters, adaptation, Force discipline

What the code study showed (bg_saber_jk2.c, w_saber_jk2.c):

- **A riposte is decided on the bounce itself.** When a swing is blocked, 1.02 reads the keys of that very
  frame: attack held + a direction goes straight into the next swing, never from the bounced swing's start
  quadrant; attack released returns to ready. The server handles the bounce inside the same frame, so a bot
  cannot react to it afterwards. The riposte has to be prepared: during a swing into a guarding enemy, the
  bot now holds attack + the riposte direction. The direction starts on the side away from his blade, and red
  aims low, at the strong of his blade and his feet. This is why red ripostes never appeared before.
- **The insta-counter.** From a parry, 1.02 goes straight into the attack the parry ends in, once the
  parry's 150 ms are over. The bot holds attack through its parry until that swing has started.
- **Blocks only happen from the ready pose.** The 1.02 check fails during a swing's start, the swing, the
  return and transitions. In the first round almost every hit came in exactly those states (2 blocks in a
  4-minute duel). Changes:
  - no swing, lunge, flip or DBS set-up into an enemy whose own swing is under way (stay in the guard, block,
    then counter);
  - the bot's own wind-up time is measured (0.4-0.5 s, not the 0.22-0.3 s assumed), so "his swing starts
    later than ours lands" is judged correctly;
  - no swings out of reach: none while approaching or pursuing, chains only while he is in reach, and probes
    only inside reach;
  - circling at walking speed, stepping in during our own wind-up;
  - when his swing comes while ours runs, chain into the swing that crosses his (intersection) rather than let
    go into the return.
- **Intersections from the return state are off.** In tests the aimed counter-swing met his blade once in
  about 70 tries: 1.02 tests the blade against an 8-unit box once a server frame. They only cost time.

Opponent adaptation (per opponent, from what a player sees). The bot learns:
- whether he ripostes his bounced swings: then the first parry stays a block, and the counter follows the next;
- whether he blocks many of its swings: then it picks directions he has not been blocking, and the DBS more
  often;
- whether he punishes its returns: then it probes less;
- whether he is aggressive: then it relies more on block and counter;
- against red with a lighter style, it keeps to the edge of red's reach and strikes in red's long return.

Force: inside saber reach, the other bot layers may not use Force at all. The user had seen bots "spamming
force while bumping into the enemy saber without defending". A hand held out for push, pull, grip, lightning
or drain cannot block in 1.02. The JK2 layer itself uses Force up close at two moments only:
- a push at an enemy coming through the air (DFA, flip, jump attack);
- a pull right after his swing ended short of us (the force-fight guide), followed by a strike.

Drain at a distance now starts at 200 units.
