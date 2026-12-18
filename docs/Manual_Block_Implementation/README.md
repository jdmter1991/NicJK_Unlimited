# Manual Block Button

An optional, independent input that lets a player block deliberately with the saber. It is **not a saber
combat system**: it does not appear among the saber systems and does not change how any of them attacks.
Each saber system keeps its own attacks, animations and collision; while the button is held, the block itself
follows the rules below (block points, synced blocks) in every system.

It replaces NicJK's former MB2-style manual blocking (`g_mb2manualblock`), which was a combat system of its own
(block points, perfect blocks, a guard on alt attack). That system is gone; see [removal.md](removal.md).

## For players

1. Saber options (NicJK options, SABERS tab, page 2): **Manual Block Button: On** (`cg_manualBlock 1`).
2. Hold the **right mouse button** (alt attack) to block. It is the block only while the Manual Block Button is on
   (the server's `g_manualBlock 1` and the player's `cg_manualBlock 1`) and a lit saber is in hand. With a gun it is
   alt fire. With the button off it is the saber throw, as always.
3. A separate key works too: Controls > Attack > **Manual Block** (`+block`).

While right mouse is the block, alt attack itself is not sent with the saber. The saber throw, and alt-attack saber
moves such as staff kicks and attack + alt attack combinations, need the button off (`cg_manualBlock 0`) or a holstered
saber.

While held (with a lit saber in hand): you hold a block pose, you cannot swing, kick, throw or do a kata, and you
move at walking pace. The pose follows the movement keys - no key (or S alone) the idle guard (one saber: the
user's own two-handed guard, `BOTH_MANUALBLOCK_GUARD`; skeletons without it, dual and staff: the top parry), W top,
W+A / W+D top left / right, A / D left / right, S+A / S+D bottom left / right. A block that happens plays on the
side the attack comes from (see Synced blocks). There is no "blocking" text or indicator: the pose is the sign.

**Block points.** While held, the block always stops saber attacks (specials included, from any side) as long as
block points remain - no random rolls, stance or defence checks. It does not stop them with no saber to block with,
in a stagger (broken parry) or during a swing of one's own. The points (0 - 100) are always shown as a bar on the
right of the screen while the server allows the button. Holding drains 4 per second; each blocked swing costs, by the
attacker's stance, fast 8, Tavion 10, dual 12, medium / staff 14, strong / Desann 20, special moves 35 (once per
swing); they come back at 10 per second 2 s after the block was last held or used. When a swing costs more than is
left, the guard breaks (a broken parry, the stagger) and hits land on health until the points come back. (The bar is
ps.cloakFuel, as MB2's was; a player carrying the cloak item keeps it as the cloak's.)

**Synced blocks.** A held block does not go through the clash code's random outcomes (deflections, saber locks):
the defender knocks the blade aside on the side the attacker's swing comes from (its start quadrant mirrored) with
base JKA's knockaway animation - an animated block, where JKA's ordinary parry is a 2-frame pose - and the attacker's
blade bounces back off it, so the two animations meet. Specials play on (they cannot be interrupted); only the
defender blocks.

## For server owners

| Setting | Default | |
|---|---|---|
| `g_manualBlock` | 0 | Experimental and optional, off by default and not saved: the host turns it on for a session. 1: players may use the Manual Block Button (each still turns it on for himself). 0: the button does nothing. Also in the host menu: Advanced > NicJK Expanded Options. |

`saberSystemInfo` (server console) shows the saber system and whether the button is allowed.

## Saber systems

See [compatibility.md](compatibility.md). Every NicJK saber system - JKA, JK2 1.02 and jka_jk2_1.02 - uses the
shared button through a small adapter in its own block decision. A system with a block of its own (a faithful
port such as Revenge of the Sith would be) declares native ownership instead: see [native-block.md](native-block.md)
and [integration.md](integration.md).

## How it works

- **Input.** `+block`/`-block` hold `BUTTON_BLOCK` (bit 16 of the command buttons). The client engine sends it only
  with `cg_manualBlock 1`, to a server that reads it, and never while a menu, the console or chat has the keys or
  the game window is in the background.
- **Network.** The game's command buttons travel as 16 bits; bit 16 needs more. Engines agree on it, once per
  connection: the server announces `sv_ucmd32 1` in its system info, and the client's connect request carries
  `ucmd32 1` in its user info. Only when both are true are the command buttons of that connection sent as 32 bits
  (`msg_ucmdButtonBits`). Both sides decide from the same connect string and never change it during the
  connection, so they always read what the other wrote - also if a full user info had to drop the key, or a later
  user info change is delayed by flood protection. An older client or server on either side keeps the 16-bit
  field; the block button then simply never arrives. Demos are unaffected (they record what the server sends, not
  commands). Bots' commands do not cross the network and always carry it.
- **Server info.** The client's movement prediction needs the server's `g_manualBlock` and the expanded game
  settings. They travel as one server info key, `njkx` (nine numbers, see `G_UpdateExpandedInfo`), built from the
  game's own values - separate keys pushed the 1024-character server info over its limit, and the engine then
  silently drops keys.
- **State.** Each frame's movement code (`BG_ManualBlockCmd`, shared by the server and client prediction) decides
  from that frame's command whether the player is blocking: allowed by the server, the saber system uses the
  shared button, a lit saber in hand, alive and playing. It stores that in `playerState.userInt3` and lets go of
  attack and alt attack. Nothing is latched: the state is rebuilt every frame, so death, respawn, a weapon or
  saber change, a saber-system change or a disconnect cannot leave anyone blocking.
- **Outcome.** The server decides every block, from its own copy of that state: `WP_SaberCanBlock` /
  `WP_SaberCanBlock_JK2` (always, with points) and `G_ManualBlockReact` (the points, the synced parry and bounce, the
  guard break), called from the body-hit and blade-on-blade paths. The client never reports a block.
- **Look.** While blocking with the saber at rest, the torso holds the block pose chosen by the movement keys
  (`PM_ManualBlockStance`); a block that happens plays the parry on the side held.
- **Bots** use the button whenever the server allows it (`g_manualBlock 1`), with no feature bit:
  - they read incoming swings (20 % per skill level);
  - they start no swing, style change or Force power of their own in the 0.6 - 1 s (by skill) before a read hit lands;
  - they hold the block from 0.4 s and aim it at the side the enemy's blade is on (the game's own parry-side rule);
  - out of block points they keep out of reach until the points come back.

  Under JK2 1.02 the JK2 tactical layer holds the button itself against read swings and lets go to strike
  (docs/bot-ai/jk2-1.02/MANUAL_BLOCK_AI.md). The bot report (bot_profileEval) prints blocks, hits landed, held-block
  refusals by check, aim and blocked specials.
