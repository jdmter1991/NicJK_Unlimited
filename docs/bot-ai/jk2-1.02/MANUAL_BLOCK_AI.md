# The Manual Block Button in the JK2 1.02 bot AI

The button itself is unchanged and independent of the saber systems (`docs/Manual_Block_Implementation`): `+block`
/ `BUTTON_BLOCK`, allowed by `g_manualBlock`, always blocks while block points remain, synced knockaway + bounce,
guard break at 0 points. Bots press the same button; there is no second block system.

## Who decides for a bot

- Bots with the 1.02 tactical layer (`bot_features` 67108864) under `g_jk2_102sabersystem 1`: the layer
  (`Bot_JK2X`, step 2). The generic bot block logic skips them.
- All other bots (other saber systems, or the layer off): the generic Manual Block section in
  `BotInputToUserCommand_Head` (read, block, riposte, back off when low on points).

## The layer's block decision

- Read: one decision per enemy swing, 35 % + 12 % per skill level (skill 5: 95 %).
- Hold: a read swing that can be blocked (not a DFA or back attack - those are evaded) lands within 0.45 s, and our
  saber is not in an attack of its own; at least 15 block points.
- Keep: 0.2 s past the last threat, so the button does not flicker on and off.
- Release: the threat is over and he is open within reach - let go and strike (block-to-counter).
- While held: no swing, face him (the synced block takes the side from his swing).
- Under 15 points: no block; the 1.02 auto-block (ready pose, attack released) still works.

## Why not always block

1.02 rewards blocking from the ready pose and punishing the return; a bot holding the button all the time would
never strike and would drain its points (4 per second held). The layer blocks a read swing and returns to its
fighting choices at once.
