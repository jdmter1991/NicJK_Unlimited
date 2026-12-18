# Manual Block Button - final report (2026-12-18)

## What was built

- **An optional input, not a saber system.** `+block` / `BUTTON_BLOCK`:
  - the server allows it with `g_manualBlock`;
  - each player turns it on with `cg_manualBlock`;
  - it works under JKA, JK2 1.02 and jka_jk2_1.02 through a small adapter in each system's block decision
    ([compatibility.md](compatibility.md)).
- **Replaces NicJK's former MB2-style manual blocking** (`g_mb2manualblock`), which is removed ([removal.md](removal.md)).
- **Held block:**
  - it always stops saber attacks, specials included, while block points remain;
  - the points show as a bar on the right;
  - holding drains them and each blocked swing costs by stance;
  - at 0 the guard breaks (stagger) and hits land on health.
- **Synced, animated blocks.** The defender plays base JKA's knockaway on the side the swing comes from, and the
  attacker's blade bounces back off it. No random clash outcomes while the block is held.
- **Block poses follow the movement keys:**
  - idle: `BOTH_MANUALBLOCK_GUARD`, the user's own two-handed guard, added as new frames to `_humanoid` and
    `_humanoid_nicjk`;
  - top, top left / right, left / right, bottom left / right.
- **No text indicator:** the pose is the sign.
- **Right mouse is the block** while the button is on, with a lit saber in hand (the user's design, 2026-12-18). The
  client engine sends alt attack as the block then. With a gun it stays alt fire; with the button off, saber throw.
  `+block` stays bindable in Controls.
- **Network: 32-bit command buttons, negotiated per connection** (`sv_ucmd32` / `ucmd32`). Older clients and servers
  keep the 16-bit field and are unaffected.
- **Server info:** `g_manualBlock` and the expanded settings travel as one key, `njkx`.
- **Bots** block deliberately whenever the server allows the button (see the README). The JK2 1.02 tactical layer
  has its own handling ([MANUAL_BLOCK_AI.md](../bot-ai/jk2-1.02/MANUAL_BLOCK_AI.md)).
- **Default: off** (`g_manualBlock 0`, not saved). It is experimental; the host turns it on for a session from the
  host menu (Advanced > NicJK Expanded Options) or the console.

## Tests (logs in TaystJK_AI_Claude_Code_improvements_Builds/manual_block_tests)

| Test | Result |
|---|---|
| Player: run, hold block, block with `cg_manualBlock 0`, block with chat open / closed (client_*.log, screenshots) | The block holds and slows to walking pace; it is ignored with the opt-out and while chat has the keys |
| Engine compatibility: new server + new client, new server + old client, old server + new client (compat_*) | All connect and play. Only new + new carries the block bit |
| Each saber system with the button allowed and not (mb_jka_*, mb_jk2_*, mb_jkajk2_*, summary_matrix.txt) | Same block rules in all three. With the button not allowed, no block holds at all |
| Bots holding the block: Kyle against Tavion, 3 min (summary_matrix.txt) | JK2: 92 swings read, 193 frames held; jka_jk2_1.02: 93 read, 241 held; no errors |
| SP style damage mode (mb_sp_*) | Held blocks also stop SP-style damage (it used to skip blocks: fixed) |
| Block points and the guard break (mb_bp1/2) | Drain, per-stance costs, refill and the stagger at 0 as specified |
| Viewed in game with the user | Idle guard and directional poses accepted; synced knockaway and bounce accepted |

## Limits and open points

- **Not tested:** a real match between human players on separate machines; only loopback, a listen server and bots
  were tested.
- **The JK2 1.02 bots:** with the button allowed they use it against read swings. The A/B tests of the JK2 layer
  were run with the button off.
- **Revenge of the Sith:** no such saber system exists yet. When it comes it owns its block natively
  ([native-block.md](native-block.md)).
