# Expanded Force powers (`g_expandedforcepowers`)

Force powers of other sources beside the game's own, each described by a text file. Off by default. With 0 nothing about the game, its
network data or its controls changes.

They are powers after Star Wars: The Old Republic, listed below. NicJK ships only its own text and numbers; the native
effects come from the user's own installation (see `docs/swtorfx.md`). Without them the game's own effects are shown, where there is one that fits.

## Server

`exec nicjk_expandedforce.cfg` is a working example with every setting. In the menus: Controls > NicJK Options > Force > Server,
or "Powers of Other Games" in the NicJK Expanded Options of the advanced server settings, which leads to the same page.

| Setting | Default | |
|---|---|---|
| `g_expandedforcepowers` | 0 | 1 = on. 0 takes effect at once; 1 with the next map or `expforce reload` |
| `g_expandedforcepowers_mode` | 0 | 0 = Jedi Academy's balance, 1 = closer to the source, 2 = also the values of the profile. Read as above |
| `g_expandedforcepowers_profile` | default | which powers there are: `default`, `sorcerer`, `warrior`, `jedi`, `nocontrol`, `npc`, `cinematic`, `sandbox`, or your own. Read as above |
| `g_expandedforcepowers_control` | 1 | 0: no power stuns or roots a player. NPCs still are. Slows stay: the profile `nocontrol` leaves out Force Slow, but the powers that slow beside their damage (Chain Lightning, Telekinetic Throw and Wave) go only with `deny` |
| `g_expandedforcepowers_bots`, `_npcs` | 1 | bots and NPCs use them too |
| `g_expandedforcepowers_alignment` | 1 | dark powers for the dark side only, light ones for the light side |
| `g_expandedforcepowers_classrestrictions` | 0 | a power with `class` only for who has it (`expforce class`) |
| `g_expandedforcepowers_bossabilities` | 0 | players may use powers marked `boss`. Never those whose `users` leave players out |
| `g_expandedforcepowers_globalCooldown` | 0 | ms after any of them until the next one |
| `g_expandedforcepowers_friendlyfire` | 0 | they hurt friends, if `g_friendlyFire` allows it too |
| `g_expandedforcepowers_damageScale`, `_healingScale`, `_costScale`, `_cooldownScale`, `_rangeScale` | 1.0 | |

A power belongs to one of the game's own (`power`) and stays inside its rules: what `g_forcePowerDisable`, a duel or Ysalamiri forbid,
absorb and saber blocking all count. The strictest rule wins.

"A saber blocks it" below means: only with `g_lightningBlockEnabled 1` (default 0), when he holds his block with a lit saber and has
`g_lightningBlockCost` Force left, which it costs him. It is the same under all three saber systems, also where JK2 1.02's own saber does
not block the game's Lightning.

What lasts on somebody:

- One of each kind: a new one takes the place of the old one. A stun or root that ends later stays, also a slow that is stronger.
- For 6 s after a stun, or a root of a second or more, he cannot be held again. The power still does its damage.
- Bosses, vehicles and who sits in one, who holds a mounted gun, and two in a saber lock are never held.
- A stun ends what he casts and his own Grip, Lightning and Drain. He can do nothing with his hands, but still fall and be thrown.
- A shield takes damage before his armor does. It does not take falling, water, slime, lava, crushing or triggers. For 20 s from its
  beginning he gets no other, from nobody; such a cast costs nothing.
- Death, a duel, joining the watchers and `expforce stop` end all of it. A caster who leaves the server takes his with him.
- Who cannot be hurt now gets nothing else either, and no power can be aimed at him: just after he has spawned (`g_spawnInvulnerability`), in god
  mode, and in a game with a Jedi Master those who are not the master from one another.
- All three saber systems have the same rules, also where JK2 1.02's own Force powers ask for less (somebody in a race, on the ground, in a
  special move, with Absorb). Private duels under JK2 1.02's are always without Force powers, so without these too.
- A fighter under the rules of ROTS takes the damage, but it does not push him, and he is never stunned, rooted, slowed, healed or shielded.

| Command | |
|---|---|
| `expforce list` | the powers of this server. The only one that players may use without cheats |
| `expforce inspect <power>` | every value and where it comes from |
| `expforce casts`, `expforce states` | what runs now; who is stunned, rooted, slowed, hurt or healed over time, or has a shield, and for how long |
| `expforce give <who> <power>`, `take <who> <power>` | allow one that needs a grant, or forbid it |
| `expforce class <who> <classes\|none>` | |
| `expforce cast <who> <power> [at whom]`, `stop <who\|all>` | `cast` needs `sv_cheats` |
| `expforce bots` | for each bot what its looks for a power came to |
| `expforce reload`, `expforce validate` | read the files again; check animations, visuals, effects and sounds |

`<who>` is a number, a player's name, an NPC's targetname or `me`.

## Player

| | |
|---|---|
| Controls > NicJK Options > Force | "Force": the look and the screen. "Powers": the powers of this server, with what each does and why one is not for you; from there into a quick slot. "Keys": the keys below |
| Default keys | R: the wheel, G: use the power chosen there. For these NicJK moves two of the game's defaults: Use goes from R to E, the next Force power from E to X (`nicjk_binds.cfg`). Only a new config and "reset to defaults" get them; keys that you have saved stay |
| `bind mouse4 "+expandedforce swtor_force_lightning"` | a channel like this one for as long as the key is held. For a cast one press is enough: it goes on when the key is up |
| `bind F2 "useforcepower dark_blast_playable"` | once. Again while it lasts: stops it. Without a name: lists them |
| `bind F3 "useforcepower dark_blast_cinematic_playable"` | the blast of the cutscene with Valkorion and Marr. Like the other one it needs a grant: `expforce give <player> <power>`, or the profile `sandbox` |
| `expandedforcenext`, `expandedforceprev`, `+expandedforceselected` | choose one, and use the chosen one |
| `cg_expandedForceSlot1` to `8` | the id of a power each: the quick slots. They stay when another server does not have the power |
| `bind mouse5 "+expandedforceslot 1"` | uses the power of that slot, a channel for as long as the key is held |
| `expandedforceslot 1 swtor_force_lightning`, `expandedforceslot 1 none` | fills or empties a slot. Without a power: says what is in it |
| `bind mouse3 "+expandedforcewheel"` | the wheel: hold the key, choose with the mouse, let go. You keep walking. First the quick slots, then the powers by category; the keys of `expandedforcenext` and `expandedforceprev` turn its pages. An open menu, the console, the chat or death close it without a choice |
| `cg_expandedForceWheelUse 1` | letting go of the wheel also uses the power once |
| `cg_expandedForceHud` | 0 = nothing, 1 = a line with the chosen power, its cooldown and the cast bar, 2 = also the quick slots at the bottom |
| `cg_expandedForceSelected` | the power chosen last; the game writes it |
| `cg_swtorForceVisuals 1` | the game's own Lightning and Drain look like SWTOR's, on any server. Only the look. 2: as in your own `cosmetic custom` block (below), the rest as with 1 |

The server decides about everything; the client sends which power and whether the key is held, in bits 18 to 27 of the command's buttons.
A server and a connection without the 32-bit buttons cannot carry them. Clients with another cgame see the pose, the sounds, the game's own
beam and the impact. Who follows a player sees what that player's client is sent.

A power that you may not use is grey, in the menu with the reason: the side, the class, a grant, a boss, or `g_forcePowerDisable`. The
server says so and changes it while you play.

At least 500 ms lie between two beginnings. A key that goes down while the last power still holds the hands waits for them, up to a second.
Blocking with the saber ends what the hands do. A projectile that has left them flies on, also when its caster blocks, dies or is teleported.

Bots and NPCs heal below 60 % of their health, put a shield on themselves when an enemy is near, and do not hold or burn who is held or burns.
Bots choose among the powers that reach as far as the enemy is away. `expforce bots` says what their looks came to: "out of reach" is too far, too near,
protected or behind something, "looks elsewhere" that he is not at the crosshair.

### Pictures

NicJK ships none. A power without one gets a square in the colour of its category with two letters; its edge is red for the dark side, blue for
the light side and white for the others. A picture is `gfx/expforce/<id>.png`, or the path in the power's `icon`, without an ending. Pictures
from your own installation of SWTOR belong to that game: do not publish them.

## The powers

In mode 0, one use against one enemy. The id begins with `swtor_`, except Dark Blast's.

| Power | Id | Cast | Cooldown | Cost | |
|---|---|---|---|---|---|
| **Inquisitor**, dark | | | | | |
| Force Lightning | `force_lightning` | channel 3 s | 6 s | 4 x 10 | 4 x 12 damage. A saber blocks it |
| Shock | `shock` | 0.5 s | 6 s | 20 | 18 damage within 310 units. A saber blocks it |
| Lightning Strike | `lightning_strike` | 1.5 s | - | 25 | 22 damage. A saber blocks it |
| Chain Lightning | `chain_lightning` | 2.5 s | 6 s | 35 | 24 damage to the target and up to 7 others within 248 units of it, rooted for 0.5 s and at half speed for 6 s. A saber blocks it |
| Thundering Blast | `thundering_blast` | 1.5 s | 9 s | 30 | a projectile, 32 damage. A saber blocks it |
| Crushing Darkness | `crushing_darkness` | 2 s | 15 s | 30 | 15 damage, then 6 x 3 in 6 s |
| Force Slow | `force_slow` | 0.7 s | 12 s | 15 | 8 damage within 310 units, half speed for 6 s |
| Electrocute | `electrocute` | 0.2 s | 30 s | 30 | 10 damage within 310 units, stunned for 1.5 s (mode 1: 4 s). A saber blocks it |
| Static Barrier | `static_barrier` | - | - | 35 | the friend at the crosshair or oneself: a shield for 25 damage, 30 s at most |
| Dark Heal | `dark_heal` | 1.5 s | 6 s | 45 | heals the friend at the crosshair or oneself by 20. A hit of 15 interrupts it |
| Volt Rush | `volt_rush` | 0.5 s | 10 s for each use | 20 | 14 damage. Three uses, which come back one after the other. A saber blocks it |
| Unnatural Preservation | `unnatural_preservation` | 0.3 s | 40 s | 25 | heals oneself by 25 |
| **Warrior**, dark | | | | | |
| Force Scream | `force_scream` | 0.3 s | 12 s | 25 | a projectile over 310 units, 28 damage |
| Disruption | `disruption` | - | 12 s | 5 | within 124 units: ends what he casts, and that power waits at least 4 s; also ends his own Grip, Lightning and Drain. No damage, nothing against bosses |
| **Consular**, light | | | | | |
| Disturbance | `disturbance` | 1.5 s | - | 25 | a slow projectile, 22 damage |
| Telekinetic Throw | `telekinetic_throw` | channel 3 s | 6 s | 4 x 10 | 4 x 12 damage, half speed |
| Telekinetic Wave | `telekinetic_wave` | 2.5 s | 6 s | 35 | as Chain Lightning, but a saber does not block it |
| Mind Crush | `mind_crush` | 2 s | 15 s | 30 | as Crushing Darkness |
| Project | `project` | - | 6 s | 22 | a rock out of the ground at a target within 310 units, 20 damage |
| Force Stun | `force_stun` | 0.4 s | 30 s | 30 | as Electrocute, but a saber does not block it |
| Force Armor | `force_armor` | 0.5 s | - | 35 | as Static Barrier |
| Benevolence | `benevolence` | 1.5 s | 6 s | 45 | as Dark Heal |
| Force Mend | `force_mend` | 0.3 s | 40 s | 25 | as Unnatural Preservation |
| **Others** | | | | | |
| Dark Blast | `dark_blast_playable`, `dark_blast_cinematic_playable`, `dark_blast_npc` | 0.5 s | 6 s | | a projectile. Players need a grant, the last one is for NPCs |

Costs, damage and healing of mode 0 are NicJK's own, and so are the cooldowns of the two heals: SWTOR gives them none, and two healers would
never end a duel. SWTOR's cooldown of the two stuns is 60 s; mode 1 has it. The profile `sorcerer` has the Inquisitor's powers, `warrior` the
Warrior's, `jedi` the Consular's, `default` all of them, `nocontrol` all but the two stuns and Force Slow.

## Maps, scripts and NPCs

`target_expandedforce`: `ability`, `target` (where to, or at whom), `target2` (who, or from where), `speed`. A trigger or a script's `use` starts
it. With `dark_blast_cinematic_projectile` it only shows the projectile: no damage, no cost, no caster.

An NPC gets a power in its `.npc` file, up to four, each with a weight: `expandedForce "dark_blast_npc 40"`. NPCs with the Jedi's behaviour
choose them by themselves; for others use `target_expandedforce`.

## Files

`ext_data/forceabilities/*.ability`. Mistakes, also a second block with the same name, are printed with file and line, and that block is left
out. At most 128 KB a file, 255 powers, 255 visuals, 256 values for effects (`param`), 32 profiles, 512 changed values, 255 characters in
one pair of quotes, 1023 in all `allow` lines of a profile together, 255 in all `deny` or `grant` lines.

All modes and profiles are checked, whichever the server uses: names in a profile that no file has, and changed values that are only wrong
together with the others. Where the server does use such values, the power is left out.

Sounds and impact effects that the server starts take numbers that the map needs too. The powers take at most 32 for sounds and 8 for
effects, fewer when the map has used up nearly all. What gets none is left out, with a warning.

```
ability <id> { ... }		what a power does. An id: a to z, 0 to 9 and _
visual <name> { ... }		what clients show for it
profile <name> { ... }		what a server offers
cosmetic <name> { lightning <visual>  drain <visual> }
```

### cosmetic

The look of the game's own Lightning and Drain with `cg_swtorForceVisuals`. The shipped one for Drain is the "Life Drain" of an NPC. A set of
your own goes into a file of your own, with one key on a line:

```
visual my_drain
{
	caster	"exp/02/yavin_4/world_arc/lightning_drain_caster_01"
}
cosmetic custom
{
	drain	my_drain
}
```

`caster` is played from him to whom the game's own power goes for: levels 1 and 2 along the line of his view, level 3 to the nearest figure
within 60 degrees of it (Lightning 300 units, Drain 512). `arc` runs from him to that figure (`from arc target`: the other way), `target`
lies on it, `end` comes when he stops and still lives. The
visual's delays do not count: the game's damage begins at once. The game's own picture is drawn as long as there is no other: an effect that
is not installed, `cg_swtorFX 0`, `cg_noFX 5`, all places for effects taken, and Drain without anybody in reach.

### ability

Numbers of the rules are followed by their origin: `src` (as in the record named by `source`), `src:<number>` (another record), `calc` (worked out
from it) or `nicjk` (ours). One without it is an error.

| Key | |
|---|---|
| `name`, `provenance`, `source "<record>" <number>` | for people; `expforce inspect` prints them |
| `kind` | `instant`, `cast`, `channel`, `projectile`, `cinematic` |
| `target` | `enemy` (needs one), `aim` (without one, straight on; not for a channel), `self`, `ally` |
| `power` | the power of the game whose rules it follows. Needed |
| `side`, `class`, `users`, `boss`, `needs_grant` | who may use it. `users "player bot npc"` |
| `cast_ms`, `channel_ms`, `tick_ms`, `first_tick_ms`, `recovery_ms` | times in ms |
| `cooldown_ms`, `global_ms` | both count from the effect on: who is interrupted before it pays nothing |
| `charges` | 1 to 8 uses, each of which comes back after `cooldown_ms`, one after the other. Not together with `group` |
| `group` | a word: powers with the same one share a cooldown, the one last used says how long |
| `resets "<ids>"` | when it takes effect, the cooldowns of these end; of one with `charges`, one use comes back |
| `gain` | so much Force comes back when somebody was hit: once for each release and each tick, however many were hit |
| `interrupt_ms` | ends what the victim casts, and that power waits at least so long, with all its `charges`; what was ready before is ready again then. Also ends his own Grip, Lightning and Drain. Bots use a power without damage only for that |
| `cost`, `cost_tick`, `damage`, `damage_tick`, `heal`, `heal_tick` | |
| `stun_ms`, `root_ms` | he can do nothing; he cannot walk. 15 s at most |
| `slow`, `slow_ms` | what is left of his speed in percent, 1 to 99, and for how long |
| `status_break_ms` | damage ends the stun and the root when they are older than this, also that of a hit which leaves something itself. Without it nothing does |
| `over_ms`, `over_tick_ms`, `damage_over`, `heal_over` | after the hit, in every tick, 64 ticks at most. No knockback, no saber, and his death ends it |
| `shield`, `shield_ms`, `shield_lock_ms` | how much damage it takes and for how long; so long after its beginning he gets no other |
| `range`, `radius`, `speed` | units, units per second |
| `range_min` | nearer than this it cannot be begun; who comes nearer afterwards is still hit |
| `aim`, `arc` | how far from the crosshair a target may be when it is chosen, in degrees; the whole angle in which it must stay. Both count to the nearest point between the target's feet and head |
| `max_targets`, `homing`, `saber_block`, `break_hit` | `max_targets`: with a `radius`, the target and the nearest others round it that it can see. `break_hit`: a hit of at least this much interrupts it, 0 = none does |
| `move` | `free`, or `stop`: a step interrupts it |
| `anim_cast`, `anim_cast_ms`, `anim_loop`, `anim_hold_ms`, `anim_release`, `sound_start`, `sound_hit` | animations of `animations.cfg`. `anim_hold_ms`: after the release the loop stays this long, for effects that stay on the hand; then comes `anim_release`. All of it lies within `recovery_ms` |
| `visual`, `icon`, `wheel`, `bot_weight`, `bot_min` | `wheel`: `damage`, `control`, `defense`, `movement`, `support`, `special`. `bot_min`: bots keep this distance |
| `mode 1 { ... }`, `mode 2 { ... }` | other values in that mode |

### visual

| Key | |
|---|---|
| `caster`, `projectile`, `impact`, `target`, `end`, `release`, `arc` | a native effect: its path or a short name of `ext_data/swtorfx.cfg`, then a delay in ms if it has one |
| `fallback <one of these> "<effect>"` | an effect of the game where the native one is not installed. For an `impact` that names no native one: where nothing native shows the hit, that is no `arc`, no `target` and no projectile that flies by itself |
| `again <caster, projectile or target> <ms>` | that effect starts again each time so long after its beginning: for one that ends by itself before the power does |
| `stop <place> <ms>` | that effect ends so long after its beginning |
| `from <caster or arc> target` | that effect runs from the target to the caster |
| `param <place> <name> "<value>"` | a value for that effect, as its file names it. Of several words one is taken, the same on all clients; a name with `@` takes the whole text |
| `moves` | `self`: the projectile effect flies by itself; `host`: the client carries its beginning along; `both`: its beginning and its end |
| `beam` | `lightning` or `drain`: the game's own beam, for clients without the native effect |

`caster` plays from the beginning of the cast, `release` once when the power leaves the hand, `arc` once from the caster to the victim when it
hits, `impact` where it hits, `target` on the victim, `end` on the caster after a channel. With several victims each has its own `arc`,
`impact` and `target`. When very many are hit at once, the last ones have the damage without the picture.

With a stun, root, slow, shield or damage over time, `target` stays as long as the last of them, and `end` is played on the victim when it is
over. Who comes later sees `target` too.

### profile

`allow "<ids>"`, `deny "<ids>"`, `grant "<ids>"`; an id may end in `*`. `set <power> <key> <value>` counts in mode 2 only, also for `visual`.
The kind, the name and the `power` cannot be changed.

## Between the modules

| | |
|---|---|
| `xfs <classes> <letters>` | server command to one player: the classes that he has as bits, then for each power by its number a letter, `a` = he may use it, others: `expForcePermission_t` in `bg_expforce.h`. Sent when it changes. A letter that a client does not know counts as `a`; the server decides in any case |
| `cg_expforceState`, `cg_expforceCooldowns` | cgame writes them for the menus, which are another module. The first has the hash of the powers and `sv_serverid`, so that it does not count for another map; it is written again when `sv_serverid` changes, because after a `map_restart` the letters may come first. The second has the clock (0 while the game stands: alone with bots an open menu pauses it) and the ms that were left then |
| the entity of a cast | `modelindex2` 201. `torsoAnim` bit 0: another victim of the same cast; bits 1 to 5: he is stunned, rooted, slowed, hurt or healed over time, shielded by it. `eventParm` 6 (`EFS_ACTIVE`): only what lasts is left, `pos.trTime` and `pos.trDuration` say from when and how long |
| `nicjk_cgext` 4 | the engine has `ExpForce_Wheel`: while it is on, the mouse goes to the wheel and not to the view. With an older engine the next and previous keys move the pick |

`xfs` goes only to clients that say that they know the powers. One that knows them but not `xfs` (a build of this branch from before it) prints
"Unknown client game command: xfs" when it comes and works as before. A client with all this on an older server shows no reasons and no grey.

## Where the numbers come from

- Times, cooldowns, costs, ranges and speeds marked `src` or `calc` were read from the records of an installed client.
- SWTOR measures distances in units of 10 m. One of them is 310 game units here; that is inferred from the sizes of the characters.
- That Force Lightning hits four times (at 0, 1, 2 and 3 s) is inferred from its record, not measured.
- The server's damage formula is not in the client. All damage is NicJK's own, or in mode 1 only the part of the record that is a share of a
  standard health.
- `DarkForceBlastProjectile` is not in the installed archives. The cinematic projectile needs it from a package made elsewhere; without it the
  fallback is shown.

## What was tested

- Verified by programs that run the real source files with stand-ins for the engine: the letters of `xfs`, slots, the pick and the closing of
  the wheel, the list and its texts, the cooldowns in the menu while the game is paused, that all option pages load, that no item lies over
  another and that no text is wider than its place.
- In the same way: charges, shared and ended cooldowns, on the server, in the bar and in the menus; `interrupt_ms`, `gain`, `range_min`;
  that a saber takes the powers marked so alike under all three saber systems, and none with `g_lightningBlockEnabled 0`; that values reach
  the effect layer when an effect begins, and are the same for the same cast.
- In the same way, each compared with the same program without its rule: an interrupted power with stored uses counts the same for the server and
  the player, whatever he did before; no shipped power shows an effect of the game while its native ones are there; who cannot be hurt gets nothing;
  who may be touched is the same under all three saber systems; bots do not choose what is too short, and weigh a saber that blocks alike.
- In the same way: several victims, the nearest first, not through walls, one place in the entity list for each (ten casters with eight
  victims each: 80 hits, 62 pictures); `release` and `arc`.
- In the same way, under all three saber systems: every shipped power against one enemy, what lasts with frames of 8, 50 and 700 ms, what ends
  it, the 6 s without a second stun, the shield, fighters under the rules of ROTS, and bots that use each power when it makes sense.
- Not seen in the game yet: everything that lasts. That a stunned player's own client does not walk ahead of the server is inferred from the
  code of the movement; with a real connection it is not tried.
- Not seen in the game yet: Project, Volt Rush, Disruption and the beam of Drain.
- In the same way: the look of the game's own Lightning and Drain with a target that changes, `cg_swtorFX` switched off and on during a map, all places
  for effects taken, the reach of each level. Its picture in the game with these changes: not seen yet.
- Not seen in the game yet: menus, bar and wheel. That the bar at y 446 is free of the game's own displays is inferred from their positions.
- Unknown: how they look with a changed `cg_hudFiles` or with much text in the chat.

## Not there yet

SWTOR's own cast animations on the client (the powers use poses of the game), sets of quick slots for each class, a choice of the class by the
player, `cg_swtorForceVisuals` for other powers than Lightning and Drain,
pictures of the powers in the package that `tools/swtorfx` makes.
