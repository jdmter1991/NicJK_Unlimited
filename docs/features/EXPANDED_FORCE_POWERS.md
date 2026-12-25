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
| `g_expandedforcepowers_profile` | default | which powers there are: `default`, `inquisitor`, `warrior`, `jedi`, `valkorion`, the eight classes (`sorcerer`, `assassin`, `juggernaut`, `marauder`, `sage`, `shadow`, `guardian`, `sentinel`), `nocontrol`, `npc`, `cinematic`, `sandbox`, or your own. Read as above |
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
| `cg_expandedForceAnims` | 1 (default) = SWTOR's own cast animations on models whose skeleton file has them ("SWTOR's own clips" below), 0 = always the game's. Only what you see |
| `cg_expandedForceSelected` | the power chosen last; the game writes it |
| `cg_swtorForceVisuals 1` | the game's own Lightning and Drain look like SWTOR's, on any server. Only the look. 2: as in your own `cosmetic custom` block (below), the rest as with 1 |

The server decides about everything; the client sends which power and whether the key is held, in bits 18 to 27 of the command's buttons.
A server and a connection without the 32-bit buttons cannot carry them. Clients with another cgame see the pose, the sounds, the game's own
beam and the impact. Who follows a player sees what that player's client is sent.

A power that you may not use is grey, in the menu with the reason: the side, the class, a grant, a boss, or `g_forcePowerDisable`. The
server says so and changes it while you play.

At least 500 ms lie between two beginnings. A key that goes down while the last power still holds the hands waits for them, up to a second.
Blocking with the saber ends what the hands do. A projectile that has left them flies on, also when its caster blocks, dies or is teleported.

Some powers strike a moment after their cast bar is full, when SWTOR's animation does. They are paid for then, and their cooldown runs. In that
moment (0.2 to 0.7 s) nothing interrupts them any more and a block only frees the hands; but if the caster dies, is stunned, gripped, knocked down or teleported,
also after a block, or the target is gone, was moved elsewhere (more than 512 units at once) or may not be hurt any more, nothing happens and what it cost is
lost. A target that walks out of reach in that time is still hit.

Where SWTOR's effects are shown (`cg_swtorFX 1`, and the package has some of that power) SWTOR's sounds are heard and the game's own are not, and a hit
of a lightning power shows no electric shell of the game; that of the game's own Lightning stays. Without them all sounds as before, and also with a package from
before it had sounds (`audio_ability_general_dummy` is missing). A single sound that the package lacks is silent and named once in the console.
`cg_screenShake 2`: Force Scream and Project shake the view of who casts them, as in SWTOR; 1 and 0 leave that away.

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
| Discharge | `discharge` | 0.5 s | - | 20 | 4 damage, 6 x 3 damage in 18 s |
| Discharge (Darkness) | `discharge_dark` | 0.8 s | 10 s | 25 | 14 damage, 248 units round the target |
| Discharge (Deception) | `discharge_surge` | 0.5 s | 8 s | 20 | 16 damage |
| Ball Lightning | `ball_lightning` | 0.1 s | 6 s | 30 | 24 damage, a saber blocks it |
| Lightning Bolt | `lightning_bolt` | 1.5 s | - | 28 | 22 damage, 70 % speed, a saber blocks it |
| Lightning Flash | `lightning_flash` | 0.4 s | 15 s | 35 | 28 damage, a saber blocks it |
| Demolish | `demolish` | 2 s | 15 s | 30 | 12 damage, 6 x 3 damage in 6 s |
| Creeping Terror | `creeping_terror` | 0.2 s | - | 25 | 3 damage, 6 x 3 damage in 18 s, rooted for 1.5 s |
| Affliction | `affliction` | 0.3 s | - | 20 | 3 damage, 6 x 3 damage in 18 s |
| Depredating Volts | `depredating_volts` | channel 3 s | 6 s | 4 x 10 | 4 x 10 damage, 50 % speed |
| Dark Infusion | `dark_infusion` | 2.5 s | 6 s | 45 | heals by 26 |
| Resurgence | `resurgence` | 0.2 s | 6 s | 30 | heals by 4, heals 3 x 3 in 9 s |
| Innervate | `innervate` | channel 3 s | 9 s | 4 x 14 | heals 4 x 7 |
| Force Leech | `force_leech` | 1.5 s | 12 s | 35 | 24 damage, 35 % of the damage heals him |
| Death Field | `death_field` | 0.3 s | 15 s | 35 | a place on the ground, 155 units round it, 20 damage, 10 % of the damage heals him |
| Force Storm | `force_storm` | channel 3 s | 8 s | 3 x 14 | a place on the ground, 248 units round it, 11 damage each second |
| Overload | `overload` | 0.3 s | 15 s | 25 | all in 120 degrees ahead within 468 units, 8 damage, throws them back |
| Dark Ward | `dark_ward` | 0.5 s | 30 s | 20 | 15 % less damage for 15 s, 10 hits at most |
| Revivification | `revivification` | 2.0 s | 20 s | 50 | a place on the ground, 248 units round it, heals by 3 each second, stays for 10 s |
| Roaming Mend | `roaming_mend` | 0.2 s | 15 s | 40 | every hit he takes heals him by 7, 4 times in 30 s, and it goes on to the next friend |
| Extrication | `extrication` | 0.6 s | 60 s | 30 | pulls the friend to him |
| Force Shroud | `force_shroud` | 0.3 s | 60 s | 30 | 100 % less damage from the Force for 3 s, takes up to 4 bad effects off |
| Expunge | `expunge` | 0.5 s | 12 s | 15 | takes up to 2 bad effects off |
| **Warrior**, dark | | | | | |
| Force Scream | `force_scream` | 0.3 s | 12 s | 25 | a projectile over 310 units, 28 damage |
| Disruption | `disruption` | - | 12 s | 5 | within 124 units: ends what he casts, and that power waits at least 4 s; also ends his own Grip, Lightning and Drain. No damage, nothing against bosses |
| Undying Rage | `undying_rage` | 0.7 s | 90 s | 50 | 99 % less damage for 3 s |
| Raging Burst | `raging_burst` | 0.8 s | 15 s | 26 | a projectile, 20 damage |
| Force Rend | `force_rend` | 0.5 s | 15 s | 15 | 6 damage, 3 x 4 damage in 9 s |
| Cloak of Pain | `cloak_of_pain` | 0.7 s | 60 s | 25 | 20 % less damage for 6 s, a hit renews it, 30 s at most, who hits him takes 3 |
| Enraged Defense | `enraged_defense` | 0.7 s | 90 s | 35 | every hit he takes heals him by 4, 8 times in 10 s, only at 70 % health or less |
| Force Camouflage | `force_camouflage` | 0.4 s | 45 s | 40 | 50 % less damage for 4 s, takes up to 4 bad effects off, cloaked for 4 s, 150 % speed for 4 s |
| Ravage | `ravage` | 0.3 s | 18 s | 30 | three blows with the saber in 1.2 s, 8, 8 and 14 damage, he cannot walk |
| Retaliation | `retaliation` | 0.3 s | 6 s | 12 | a blow, 16 damage. Only in the 8 s after a block. Manual Block does not stop it |
| Furious Strike | `furious_strike` | 0.4 s | 9 s | 28 | a blow, 24 damage |
| Obliterate | `obliterate` | 0.4 s | 15 s | 28 | leaps to him from 310 units, a blow, 18 damage, rooted for 1 s |
| Dual Saber Throw | `dual_saber_throw` | 0.4 s | 18 s | 30 | both lightsabers fly 930 units along his line of sight and come back: up to 8 enemies within 78 units of the line, each once, 25 damage and 50 % speed for 6 s. Only with two lit sabers |
| Impale | `impale` | 0.4 s | 15 s | 28 | a blow, 26 damage |
| Shatter | `shatter` | 0.7 s | 12 s | 28 | Force damage by way of the saber, 10 and 4 x 4 in 12 s |
| Vengeful Slam | `vengeful_slam` | 0.6 s | 15 s | 28 | all round him within 158 units, 20 damage |
| **Consular**, light | | | | | |
| Disturbance | `disturbance` | 1.5 s | - | 25 | a projectile, 22 damage |
| Telekinetic Throw | `telekinetic_throw` | channel 3 s | 6 s | 4 x 10 | 4 x 12 damage, half speed |
| Telekinetic Wave | `telekinetic_wave` | 2.5 s | 6 s | 35 | as Chain Lightning, but a saber does not block it |
| Mind Crush | `mind_crush` | 2 s | 15 s | 30 | as Crushing Darkness |
| Project | `project` | - | 6 s | 22 | a rock out of the ground at a target within 310 units, 20 damage |
| Force Stun | `force_stun` | 0.4 s | 30 s | 30 | as Electrocute, but a saber does not block it |
| Force Armor | `force_armor` | 0.5 s | - | 35 | as Static Barrier |
| Benevolence | `benevolence` | 1.5 s | 6 s | 45 | as Dark Heal |
| Force Mend | `force_mend` | 0.3 s | 40 s | 25 | as Unnatural Preservation |
| Force Breach | `force_breach` | 0.5 s | - | 20 | 4 damage, 6 x 3 damage in 18 s |
| Force Breach (Combat) | `force_breach_combat` | 0.8 s | 10 s | 25 | 14 damage, 248 units round the target |
| Force Breach (Infiltration) | `force_breach_shadow` | 0.5 s | 8 s | 20 | 16 damage |
| Psychokinetic Blast | `psychokinetic_blast` | 0.1 s | 6 s | 30 | 24 damage, a saber blocks it |
| Telekinetic Burst | `telekinetic_burst` | 1.5 s | - | 28 | 22 damage, 70 % speed, a saber blocks it |
| Telekinetic Gust | `telekinetic_gust` | 0.4 s | 15 s | 35 | 28 damage, a saber blocks it |
| Vanquish | `vanquish` | 2 s | 15 s | 30 | 12 damage, 6 x 3 damage in 6 s |
| Sever Force | `sever_force` | 0.4 s | - | 25 | 3 damage, 6 x 3 damage in 18 s, rooted for 1.5 s |
| Weaken Mind | `weaken_mind` | 0.4 s | - | 20 | 3 damage, 6 x 3 damage in 18 s |
| Cascading Debris | `cascading_debris` | channel 3 s | 6 s | 4 x 10 | 4 x 10 damage, 50 % speed |
| Turbulence | `turbulence` | 1.5 s | 9 s | 35 | 21 damage, a saber blocks it |
| Deliverance | `deliverance` | 2.5 s | 6 s | 45 | heals by 26 |
| Rejuvenate | `rejuvenate` | 0.5 s | 6 s | 30 | heals by 4, heals 3 x 3 in 9 s |
| Healing Trance | `healing_trance` | channel 3 s | 9 s | 4 x 14 | heals 4 x 7 |
| Force Slow | `force_slow_consular` | 0.7 s | 12 s | 15 | 8 damage, 50 % speed |
| Telekinetic Blitz | `telekinetic_blitz` | 0.5 s | 10 s | 20 | 14 damage, 3 uses, a saber blocks it |
| Force Serenity | `force_serenity` | 1.5 s | 12 s | 35 | 24 damage, 35 % of the damage heals him |
| Force in Balance | `force_in_balance` | 0.3 s | 15 s | 35 | a place on the ground, 155 units round it, 20 damage, 10 % of the damage heals him |
| Kinetic Ward | `kinetic_ward` | 0.5 s | 30 s | 20 | 15 % less damage for 15 s, 10 hits at most |
| Force Wave | `force_wave` | 0.3 s | 15 s | 25 | all in 120 degrees ahead within 468 units, 8 damage, throws them back |
| Forcequake | `forcequake` | channel 3 s | 8 s | 3 x 14 | a place on the ground, 248 units round it, 11 damage each second |
| Wandering Mend | `wandering_mend` | 0.5 s | 15 s | 40 | every hit he takes heals him by 7, 4 times in 30 s, and it goes on to the next friend |
| Rescue | `rescue` | 0.6 s | 60 s | 30 | pulls the friend to him |
| Resilience | `resilience` | 0.5 s | 60 s | 30 | 100 % less damage from the Force for 3 s, takes up to 4 bad effects off |
| Shadow Stride | `shadow_stride` | 0.1 s | 20 s | 30 | takes him to the target, 175 % speed for 1.5 s |
| Force Speed (Consular) | `force_speed_consular` | 0.5 s | 20 s | 25 | 200 % speed for 2 s |
| Force Cloak (Consular) | `force_cloak_consular` | 0.5 s | 60 s | 40 | cloaked for 6 s |
| **Knight**, light | | | | | |
| Force Kick | `force_kick` | - | 12 s | 5 | as Disruption |
| Guarded by the Force | `guarded_by_the_force` | 0.5 s | 90 s | 50 | 99 % less damage for 3 s |
| Awe | `awe` | 0.3 s | 60 s | 30 | all round him within 251 units, stunned for 2 s, puts the saber out |
| Focused Burst | `focused_burst` | 0.8 s | 15 s | 26 | a projectile, 20 damage |
| Rebuke | `rebuke` | 0.7 s | 60 s | 25 | 20 % less damage for 6 s, a hit renews it, 30 s at most, who hits him takes 3 |
| Focused Defense | `focused_defense` | 0.5 s | 90 s | 35 | every hit he takes heals him by 4, 8 times in 10 s, only at 70 % health or less |
| Force Camouflage | `force_camouflage_knight` | 0.4 s | 45 s | 40 | 50 % less damage for 4 s, takes up to 4 bad effects off, cloaked for 4 s, 150 % speed for 4 s |
| Saber Reflect | `saber_reflect_knight` | 0.3 s | 60 s | 25 | for 3 s the damage of powers goes back to who casts them |
| Blade Barrage | `blade_barrage` | 0.3 s | 18 s | 30 | as Ravage |
| Riposte | `riposte` | 0.3 s | 6 s | 12 | as Retaliation |
| Zealous Leap | `zealous_leap` | 0.4 s | 15 s | 28 | as Obliterate |
| Twin Saber Throw | `twin_saber_throw` | 0.4 s | 18 s | 30 | as Dual Saber Throw |
| Overhead Slash | `overhead_slash` | 0.7 s | 15 s | 28 | a blow, 26 damage |
| Plasma Brand | `plasma_brand` | 0.7 s | 12 s | 28 | as Shatter |
| Vigilant Thrust | `vigilant_thrust` | 0.6 s | 15 s | 28 | as Vengeful Slam |
| Blade Storm | `blade_storm` | 0.6 s | 12 s | 22 | the blade throws a wave as far as 310 units, 17 damage |
| Force Exhaustion | `force_exhaustion` | 0.3 s | 18 s | 35 | 6, 6, 6 and 14 damage in 3 s, slower and slower, at last 5 % speed. Needs no saber |
| **Others** | | | | | |
| Dark Blast | `dark_blast_playable`, `dark_blast_cinematic_playable`, `dark_blast_npc` | 0.5 s | 6 s | | a projectile. Players need a grant, the last one is for NPCs |

Costs, damage and healing of mode 0 are NicJK's own, and so are the cooldowns of the two heals: SWTOR gives them none, and two healers would
never end a duel. SWTOR's cooldown of the two stuns is 60 s; mode 1 has it. The profile `inquisitor` has the Inquisitor's powers, `warrior` the
Warrior's, `jedi` the Consular's and the Knight's, `valkorion` his, the Emperor's and Tenebrae's, `default` all of them, `nocontrol` all but those
that are there to hold or to slow somebody. Each of the eight classes has a profile of its own: its discipline powers are source-verified (SWTOR's
names of the powers say the discipline), which of an archetype's two classes has the shared ones is inferred.

### With the saber

These need the player's own lit saber in his hand (`saber`); without it their picture is grey. The file says when a blow falls, on whom and with how
much, and while his hands do it the blade itself hurts nobody who touches it. For the rest a blow is a saber hit like any other: armour, Protect and the
wards against weapons count, those against the Force do not. The Manual Block Button stops it and costs its owner what a blocked special move costs, once
for all blows of one power. A bubble from which sabers bounce lets none through. Who gets farther away than the range and 32 units is missed; that is paid.
Shatter, Plasma Brand, Vengeful Slam, Vigilant Thrust and the wave of Blade Storm are Force damage, as in SWTOR, only made with the blade. In SWTOR most of
these cost Rage or Focus, which NicJK does not have: in mode 1 only the cooldown holds them back.
SWTOR's coloured trails behind the blade are left out on purpose: the saber keeps the look that the game gives it. The packer leaves them out of every effect.

Dual Saber Throw and Twin Saber Throw throw the player's own two sabers, hilts and blades, in his colours; his hands are empty meanwhile.
Each has SWTOR's own throw, wait and catch where the model's skeleton file has the clips; without them both have the game's `BOTH_ALORA_SPIN_THROW`. Until they are back,
1.2 s, he can neither strike nor block, also when something else has taken his hands. Walls stop them, the bubble that repels sabers sends them back at
once, and who holds the Manual Block Button is not hurt. Who dies has them back at once. SWTOR hits everybody in the line half a second after the key,
here each one when the sabers come to him, on the way out or back (NicJK's own); line, width, number, slow and the time until the catch are SWTOR's.
With `g_jk2_102sabersystem 1` nobody has a second saber, so there they cannot be used.
A client without this cgame sees the pose and the hits, not the flight.

Left out: a second blow of a second saber, what talents add, the stuns that SWTOR has for weak enemies only.

### Valkorion, the Emperor and Tenebrae

What he does in the cinematics, as powers for everybody (`valkorion.ability`). The ids are written out here. A conversation has no rules: effects, sounds, moments and the hand are
those of the scene that `provenance` names, the animation is a piece of its own; damage, cost, cooldown and what it does to somebody are NicJK's.

| Power | Id | Cast | Cooldown | Cost | |
|---|---|---|---|---|---|
| Tutaminis | `valkorion_tutaminis` | 0.5 s + as long as the key is held | 4 s | 17 x 3 | takes 100 % off blows and shots, sabers bounce off |
| Dark Side Barrage | `valkorion_lightning` | 1.3 s + channel 6 s | 15 s | 11 x 5 | 11 x 6 damage, 45 % speed, throws him at the end, a saber blocks it |
| Power Wave | `valkorion_power_wave` | 1.1 s | 12 s | 35 | 20 damage, all in 90 degrees ahead within 1240 units, throws them back |
| Implosion | `valkorion_implosion` | 3.7 s | 30 s | 50 | 60 damage, all round him within 1085 units, throws them back |
| Stasis | `valkorion_stasis` | 0.5 s | 20 s | 35 | held for 2.5 s, puts the saber out |
| Dark Strike | `valkorion_dark_strike` | 0.8 s | 6 s | 20 | 25 damage, all in 70 degrees ahead within 500 units, throws them back |
| Power Drain | `valkorion_power_drain` | channel 5 s | 14 s | 9 x 2 | 9 x 5 damage, 50 % of the damage heals him, 30 % speed |
| Domination | `valkorion_domination` | 0.8 s | 25 s | 40 | held for 4 s |
| Crushing Grip | `valkorion_crushing_grip` | 0.4 s + channel 3 s | 18 s | 7 x 5 | 7 x 4 damage, held for 3.4 s, throws him at the end |
| Time Stop | `valkorion_time_stop` | 0.6 s | 45 s | 50 | all round him within 1240 units, held for 2.5 s |
| Unlimited Power | `valkorion_grant_power` | 0.8 s | 45 s | 20 | 50 % more damage of these powers for 10 s |
| Phase Step | `valkorion_phase_step` | 0.4 s | 10 s | 25 | 1240 units ahead at once |
| Raise the Fallen | `valkorion_raise_dead` | 1.1 s + channel 3 s | 25 s | 7 x 5 | heals 7 x 7 |
| Dark Tendrils | `valkorion_dark_tendrils` | 1.2 s | 12 s | 30 | 10 x 4 damage in 5 s, 60 % speed |
| Dark Awakening | `valkorion_dark_awakening` | 0.9 s + channel 2 s | 40 s | 5 x 6 | heals 5 x 6, 30 % more damage of these powers for 8 s |
| Shatter | `valkorion_shatter` | 0.7 s | 12 s | 20 | 10 damage, held for 0.7 s, puts the saber out |
| Twin Dark Blast | `valkorion_twin_blast` | 0.7 s | 7 s | 18 | 22 damage, 2 uses, a saber blocks it |
| Force Shield | `valkorion_force_shield` | 0.5 s | 20 s | 25 | takes 100 % off all damage, 3 hits, 4 s |
| Possession | `valkorion_possession` | 2.5 s | 45 s | 50 | 12 x 5 damage in 6 s, held for 3 s |
| Force Storm | `valkorion_force_storm` | 3 s | 30 s | 45 | 45 damage, 620 units round the target, a saber blocks it |
| The Emperor's Lightning | `emperor_lightning` | 0.4 s + channel 3 s | 5 s | 6 x 5 | 6 x 7 damage, a saber blocks it |
| The Emperor's Blast | `emperor_chain_blast` | 1.5 s | 14 s | 35 | 28 damage, 500 units round the target, a saber blocks it |
| Lightning Ward | `emperor_electric_ward` | - | 20 s | 30 | takes 50 % off all damage, 8 s, who strikes him takes 6 |
| Eruption | `tenebrae_eruption` | 3.7 s | 35 s | 55 | 50 damage, all round him within 1550 units, throws them back |
| Life Harvest | `tenebrae_rooting` | 1.2 s | 25 s | 45 | 10 damage, all round him within 1240 units, 6 x 4 damage in 3 s, 100 % of the damage heals him, rooted for 3 s |
| Lightning Burst | `tenebrae_lightning_burst` | 2 s | 8 s | 30 | 40 damage, 250 units round the target, a saber blocks it |
| Immortal Form | `tenebrae_immortality` | 1.5 s | 60 s | 50 | takes 100 % off all damage, 5 s |
| Devour Force | `vitiate_devour_force` | 1 s + channel 2.1 s | 14 s | 5 x 7 | 5 x 9 damage, 33 % of the damage heals him |
| Harmful Wave | `valkorion_harmful_wave` | 3 s | 10 s | 35 | 8 damage, all round him within 1240 units, 6 x 4 damage in 6 s |
| Dark Ritual | `valkorion_dark_ritual` | 0.2 s + channel 4 s | 10 s | 8 x 4 | 8 x 5 damage, 40 % of the damage heals him, 40 % speed |
| Affliction | `valkorion_affliction` | 0.3 s | 15 s | 20 | 3 damage, 6 x 4 damage in 12 s |
| Electrocution | `valkorion_electrocution` | 0.2 s | 15 s | 25 | 8 damage, stunned for 1.2 s, a saber blocks it |
| Project (Tree) | `valkorion_project_tree` | 1.1 s | 20 s | 35 | a tree flies in from 14 of SWTOR's units away, 40 damage, throws him |
| Project (Stalactite) | `valkorion_project_stalactite` | 1.1 s | 20 s | 35 | the same with a stalactite |

His dark missile is `dark_blast_cinematic_playable`, above. Where a scene shows something the game cannot do, the power does the nearest thing: Domination and Possession hold the victim, nobody fights
for him or plays on as another; Raise the Fallen heals, it brings nobody back; Time Stop holds who is near, all clocks go on. Harmful Wave, Devour Force, Lightning Burst and Immortal Form come from his
fights and not from a scene. Not there yet: the shadows that he leaves behind, and the burst at the end of Soul Trap. The profile `valkorion` has only his powers.

### SWTOR's opponents

For NPCs and scripts only (`swtor_npc.ability`, `users "npc"`, allowed in the profile `npc`). They cost nothing. With an asterisk: only with
`g_expandedforcepowers_bossabilities 1`. The ids begin with `swtor_npc_`.

| Power | Id | Cast | Cooldown | |
|---|---|---|---|---|
| Force Storm | `force_storm` | channel 6 s | 60 s | on a place, once a second; slows |
| Force Storm, staying | `force_storm_stay` | 3 s | 15 s | stays on its place for 6 s; a circle warns |
| Force Shockwave * | `shockwave`, `shockwave_light` | 2 s | 24 s | throws down everybody round him; Lord Modo's and Master Khoris' look |
| Force Shield * | `force_shield` | 0.8 s | 30 s | takes 70 % of each hit for 10 s, he walks at 30 % |
| Blastwave * | `blastwave` | 5 s | 20 s | 90 degrees in front of him; a cone warns |
| Blink * | `blink` | 0.1 s | 15 s | he stands beside his enemy |
| Force Slam | `force_slam` | 0.9 s | 20 s | throws down and stuns for 2 s |
| Force Blast * | `force_blast` | 3 s | 15 s | Valkorion's, throws far |
| Death Field | `death_field` | 3 s | 12 s | on a place, the health goes to him; a red circle warns |

## Maps, scripts and NPCs

`target_expandedforce`: `ability`, `target` (where to, or at whom), `target2` (who, or from where), `speed`. A trigger or a script's `use` starts
it. With `dark_blast_cinematic_projectile` it only shows the projectile: no damage, no cost, no caster.

An NPC gets a power in its `.npc` file, up to four, each with a weight: `expandedForce "dark_blast_npc 40"`. NPCs with the Jedi's behaviour
choose them by themselves; for others use `target_expandedforce`.

## Files

`ext_data/forceabilities/*.ability`. Mistakes, also a second block with the same name, are printed with file and line, and that block is left
out. At most 128 KB a file, 255 powers, 255 visuals, 256 values for effects (`param`), 32 profiles, 512 changed values, 255 characters in
one pair of quotes, 1023 in all `allow` lines of a profile together, 255 in all `deny` or `grant` lines. The ids that a server offers are sent
in three config strings of up to 1900 characters, each without what it shares with the one before it: room for all 255, unless their names are
very long. What does not fit is left out with a warning.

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
| `target` | `enemy` (needs one), `aim` (without one, straight on; not for a channel), `self`, `ally`, `ground` (a place: at the feet of who is at the crosshair, or where he looks; fixed when the cast begins. Needs `radius`) |
| `power` | the power of the game whose rules it follows. Needed |
| `side`, `class`, `users`, `boss`, `needs_grant` | who may use it. `users "player bot npc"` |
| `cast_ms`, `channel_ms`, `tick_ms`, `first_tick_ms`, `recovery_ms` | times in ms |
| `release_ms`, `release_speed` | from the end of `cast_ms` to the strike of the animation: only then it hits or flies. With `release_speed` the way to the target counts too, for something unseen that goes there so fast. Not for a channel |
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
| `flight_ms` | in place of `speed`: a projectile that takes so long from near as from far |
| `return_ms` | of `saber throw`: so long the sabers need back to his hands, after `flight_ms` out |
| `range_min` | nearer than this it cannot be begun; who comes nearer afterwards is still hit |
| `aim`, `arc` | how far from the crosshair a target may be when it is chosen, in degrees; the whole angle in which it must stay. Both count to the nearest point between the target's feet and head |
| `max_targets`, `homing`, `saber_block`, `break_hit` | `max_targets`: with a `radius`, the target and the nearest others round it that it can see. `break_hit`: a hit of at least this much interrupts it, 0 = none does |
| `cone` | with `target aim`, for `instant` and `cast`, in place of `radius`: all in so many degrees ahead of his eyes, as far as `range`; 360 = all round him |
| `knockback`, `knockup`, `knockdown` | pushes the victim away and up, units per second; `knockdown 1` also throws him to the ground |
| `hold 1` | of a channel with `cost_tick`: it has no end of its own, it lasts while the key is down and the Force suffices. `channel_ms` is then only for who has no key: NPCs and `useforcepower` |
| `knock_last 1` | of a channel: only at its end or when the key is let go. That also ends the stun and the root. Who is cut off lets the victim go without a throw |
| `saber_off 1` | puts the victim's saber out |
| `leech` | so many percent of the damage done heal him |
| `combo "<ids>"`, `combo_scale` | so many percent of the damage while one of these powers of his own lasts on the victim |
| `resist`, `resist_ms`, `resist_what`, `resist_hits` | so many percent less damage, for how long, of `all`, `force` or `weapon`, and for how many hits at most (without it: all) |
| `repel_ms` | for so long every saber bounces off him. For a channel this and `resist_ms` have to be longer than `tick_ms` |
| `repel_radius` | with it a swung or thrown saber bounces off already this far around his chest (JA units, 200 at most), from every side but not through a wall. Without it: where the blade touches him |
| `thorns` | who hits him takes so much damage |
| `renew_ms` | with `resist_ms`: every hit he takes starts it anew, but so long after its beginning it is over |
| `reflect`, `reflect_ms` | so many percent of the damage of these powers goes back to who casts them, for how long |
| `mend`, `mend_ms`, `mend_wait_ms`, `mend_hits`, `mend_jump` | health after a hit he takes, for how long, how far apart, how many times. With `mend_jump` it goes on to another friend this near after each time |
| `speed_scale`, `speed_ms` | percent of his own speed, for how long |
| `cloak_ms` | nobody sees him for so long, until he strikes or a power hits him |
| `cleanse` | so many kinds of harm end: stun, root, damage over time, slow, in this order |
| `pull 1` | with `target ally`: the friend flies to him with `speed`. Bots do not use it |
| `stride 1` | with `target enemy`: he is beside the target at once |
| `empower`, `empower_ms` | his powers of this kind do so many percent more damage |
| `area_ms` | with `target ground`: it stays there for so long and does `damage` or `heal` every `tick_ms`, the first time at once. It goes on when he does something else |
| `blink` | with `target self`: moves him so far to where he looks, or as far as there is room. Not with a flag, not in a vehicle |
| `self_below` | can only be used when his own health is at or below so many percent |
| `move` | `free`; `stop`: a step interrupts it; `still`: he cannot walk until the last blow or the end of the channel |
| `saber` | `held`: only with his own lit saber in his hand; `strike`: and it is the blade that hits, for `instant` on one enemy; `throw`: both his sabers fly out and back, for `projectile` with `target aim`, `damage`, `radius` (how near to the line), `flight_ms`, `return_ms` and a `recovery_ms` that covers both |
| `hits "8@0 14@1167"` | of `saber strike`: several blows, damage and ms after the first, 8 at most. `damage` is then their sum |
| `after_block_ms` | only so long after he parried or sent off a shot, or after his own blow was parried, and once for each time |
| `leap 1` | with `target enemy`: at the end of `cast_ms` he jumps to the target in one arc and lands beside him with the blow, `release_ms` later, from near and far alike |
| `step` | with the saber and `target enemy`: so many units towards the target during `cast_ms`, until he is beside him |
| `jump_ms`, `air_ms` | for a power with the saber: so long after the key press his feet leave the ground, and so long he is in the air. He rises and falls 2.2 times as fast as in a jump (`ps.gravity`, so his client foresees it), as with `leap`: 500 ms are 55 units, 550 are 67. With `hits` the jump may also come between two blows |
| `air_height` | with `leap` or `jump_ms`: so many units high in the same time, 200 at most |
| `slow_end` | the speed in percent at the end of `slow_ms`; from `slow` on it changes evenly |
| `damage_end` | in place of the last `damage_over` |
| `anim_cast`, `anim_loop`, `anim_release` | animations of `animations.cfg`: the wind-up, what follows it, the end. See "Animations" |
| `anim_cast_ms`, `anim_release_ms`, `anim_hold_ms` | when `anim_loop` begins, how long before the strike `anim_release` does, and how long the loop (without one, the animation of the cast) stays after the release: for effects that stay on the hand, or a power without a wind-up whose hands strike later. All of it lies within `recovery_ms` |
| `anim_cast_from`, `anim_cast_speed`, the same with `loop` and `release` | from which of its ms an animation begins, and its speed in percent. Only what a client shows |
| `anim_hand` | `left`, `right`, `both`: the hand that these animations use. It moves nothing |
| `sound_start`, `sound_hit` | the game's own, heard where the native effects are not shown |
| `visual`, `icon`, `wheel`, `bot_weight`, `bot_min` | `wheel`: `damage`, `control`, `defense`, `movement`, `support`, `special`. `bot_min`: bots keep this distance |
| `mode 1 { ... }`, `mode 2 { ... }` | other values in that mode |

### visual

| Key | |
|---|---|
| `caster`, `projectile`, `impact`, `target`, `end`, `release`, `arc`, `mark` | a native effect: its path or a short name of `ext_data/swtorfx.cfg`, then a delay in ms if it has one |
| `fallback <one of these> "<effect>"` | an effect of the game where the native one is not installed. For an `impact` that names no native one: where nothing native shows the hit, that is no `arc`, no `target` and no projectile that flies by itself |
| `again <caster, projectile or target> <ms>` | that effect starts again each time so long after its beginning: for one that ends by itself before the power does. With `over_ms` also at its very end, where the last tick is |
| `stop <place> <ms>` | that effect ends so long after its beginning. For the `impact` of an area: it stays on a victim for that long and does not start again with each tick |
| `from <caster or arc> target` | that effect runs from the target to the caster |
| `from <caster or release> self` | that effect has the caster at both its ends: for one of a scene that names a target and means him |
| `also <place> "<effect>" [ms] [target or self] [stop <ms> or with]` | a further effect that begins with that of the place, so long after it. `target`, `self`: it lies on him alone. `stop`: it ends so long after its beginning. `with` (`caster`, `release`, `target`): it goes on and ends with that place, a `release` with the power. 6 of these in one visual, 192 lines in all |
| `from impact first` | on every further victim the impact comes from the first one |
| `from projectile "<bone>"` | where a carried projectile leaves the caster, a bone name of SWTOR. Without it, or without such a bone: the server's point beside the eye |
| `flies <speed>` | for a power that hits at once: its `projectile` flies all the same, only to be seen, and the `impact` waits for it |
| `once <arc or impact>` | not for further victims |
| `tilt` | of thrown sabers: so many degrees their spin leans to the side, 0 to 90 |
| `weapon_away caster`, `weapon_away caster <from> <until>`, `weapon_away target` | the saber hangs on his belt while his hands are in the cast, or between two times in ms after its beginning; that of the victim while the power stuns him. Only what you see: the server's saber stays where it is. Sabers only, a gun stays in the hand (SWTOR puts that away too). Not with `cg_expandedForceAnims 0` or `cg_saberHolster 0` |
| `needs_hit impact` | no impact when a saber or Absorb took all of it |
| `sound <moment> "<event>" [ms] [caster or target] [loop]` | an event of SWTOR that the record of the power names, 8 at most. The moment: `caster` = the key press, `release` = the end of the cast, `impact` = the hit, `target` = when it holds him; the first two are heard at the caster, the others at the target, unless the line says so. Two lines that are alike but for that are one sound when he uses it on himself. `loop`: it ends with the cast, one of `release` with the hit, one of `target` when the power no longer holds him |
| `shake <caster, release or impact> <strength> <ms> [delay]` | the caster's own view; `impact`: that of who is hit, with each hit, without a delay. 3 at most. The strength is the record's |
| `param <place> <name> "<value>"` | a value for that effect, as its file names it. Of several words one is taken, the same on all clients; a name with `@` takes the whole text |
| `moves` | `self`: the projectile effect flies by itself; `host`: the client carries its beginning along; `both`: its beginning and its end |
| `beam` | `lightning` or `drain`: the game's own beam, for clients without the native effect |
| `hand` | `left`, `right`, `both`: the hand of the caster on which these effects sit, as their files have it. It moves nothing |

`caster` plays from the beginning of the cast, `release` once when the power leaves the hand, `arc` once from the caster to the victim when it
hits, `impact` where it hits, `target` on the victim, `end` on the caster after a channel. `mark` is the warning on the ground: it lies where a power
with `target ground` will strike, else round the caster, only while the cast bar runs, and goes with the cast even if that is broken off. With several victims each has its own `arc`,
`impact` and `target`, but for `once`; also a victim whose saber or Absorb takes it has the `arc` and the `impact`, unless `needs_hit`. When very many are hit at once, the last ones have the damage without the picture.

With a stun, root, slow, shield or damage over time, `target` stays as long as the last of them, and `end` is played on the victim when it is
over. Who comes later sees `target` too.

### profile

`allow "<ids>"`, `deny "<ids>"`, `grant "<ids>"`; an id may end in `*`. `set <power> <key> <value>` counts in mode 2 only, also for `visual`.
The kind, the name and the `power` cannot be changed.

## Animations

The server plays animations of the game, so that everybody sees a cast, whatever client he has. Which one was found by comparing the
motions, never by the name: SWTOR's own animation of the power, put on the game's skeleton, against all that somebody may do on his feet
with a saber or with empty hands. The measure is the angle between the arms, the chest and the head of both figures; the last word had pictures
of the two side by side. **A power without a blade never borrows a saber move**, even where one would come nearer: only casts and gestures. Discharge has
a swing of the staff in SWTOR; here it is a cast with both hands (`fp_force_wave`). Blink keeps SWTOR's own step.

- Up to three pieces: `anim_cast` from the beginning, `anim_loop` from `anim_cast_ms`, `anim_release` at the strike or
  `anim_release_ms` before it, after a channel always at its end. The last piece stays through `recovery_ms`. The same animation twice in a
  row does not begin anew; `expforce validate` says so. A piece that begins less than 50 ms before the strike may be left out: a server with
  20 frames a second looks no more often.
- The arm is out at the strike (the end of the wind-up and `release_ms`): `anim_release_ms` is there because an arm needs 70 to 200 ms to get there. Where
  SWTOR's own arm comes a little after the effect (Mind Crush), so does this one.
- `_from` and `_speed` take a part of an animation: a hand that is held up for a cast of 2.5 s is a few frames at 2 to 8 percent, which
  moves about as much as SWTOR's loop. They change only what a client draws. Clients with another cgame show the same animations from their
  beginning, at their own speed; the times, hits and rules are the same.
- Who runs or jumps keeps his legs, only the upper body casts. Who stands still plays the animation with the whole body, so his feet may move a little.
- On the bodies of SWTOR a cast that belongs to one hand stays on one hand when he holds no saber, where the game's own lightning is shown with both.
  With two lit sabers it is shown with both blades held out, as the game's, unless SWTOR's own clip is drawn.
- A model whose set has a motion of its own in the place of an animation shows that one as it is.
- The place and the speed count for as long as his hands are in the cast: until another animation is on him after the strike, or until the end of the pose and 150 ms.
  What the power gave may last much longer; the game's own Push or a swing with the same animation is then shown as it always is.

`hand` says on which hand of the caster the effects sit in SWTOR's files, `anim_hand` which one the animations stretch out. An effect always
stays where its file has it. If the two differ, another animation has to be found. All shipped powers cast with the left hand, as the game does; Force
Lightning, Chain Lightning and Thundering Blast have their effects on both.

The comment behind each `anim_cast` names SWTOR's animation. For Dark Blast, Force Lightning, Shock, Force Slow and most others the record of
the power names it. Inferred from the name of a state or of a group: those of Lightning Strike, Chain Lightning and Crushing Darkness while they
load, all of Thundering Blast, the end of Crushing Darkness, Mind Crush, the loop of Disturbance, Volt Rush. The cinematic Dark Blast has no
record of its own and takes that of the other two.

### SWTOR's own clips

A client draws SWTOR's animation in place of the game's where the skeleton file of the model has it. NicJK ships no such file. The server knows
nothing of it: poses, times and hits are the same for everybody, and a model without the clips shows the animations above.

- `swtor_casts.cfg` beside the skeleton file (`models/players/<set>/_humanoid.gla`) says where they are, behind the frames that `animation.cfg`
  knows. Seven words a line, `//` begins a comment: the clip's name (under 48 characters), its first frame, how many, `0` (goes round) or `-1` (once),
  frames a second (`19.6875` is allowed), the ms at which it strikes (`233,1200` if more than once, `-1` = not known), the leading hand
  (`left right both none`). At most 160 clips, in the order of their frames.
- The last clip has to end where the skeleton file ends. If it does not, the skeleton is that of another package and the whole file is left out, as it is
  with any other mistake in it: one message, and the game's animations. So both files belong into one package.
- A model with a skeleton of its own has the clips as named animations of its `animation.cfg`.
- Which power plays which clips: the table `powers` in `cg_swtorcast.c`. A power draws all of its clips or none.
- The start, then the loop, then the clip with the strike, laid so that its strike falls on the end of the wind-up and `release_ms`. A power without a wind-up
  begins its clip with the key. A clip that has less time than it needs runs faster, twice at most; the one of Volt Rush runs a
  little slower (433 ms in 500). A channel has a start, a loop and an end, of which `recovery_ms` shows 300 ms. Taken up in 120 ms, 50 from one clip to the next.
- Only while the server has the power's animation on him: a knockdown, a stun, death, a saber lock end it at once, with the game's own blend. Where it is let go while
  the server's animation stays (the switch in the middle of a cast, or a power without clips right after one with), the game's pose comes without a blend. Fighters under the rules of ROTS
  never show one. After the strike it ends with his hands, as above, also when an older power of his still lasts on somebody. Who runs keeps his legs; who stands plays it with the whole body.
- Who comes into sight when the power has already hit after a flight sees the game's animation: when it left the hand is not known.
- Who is stunned by Electrocute shows SWTOR's shock (that its state plays this clip is inferred), but the game's choke when he is gripped. For Force Stun it is not known which clip
  the victim plays, so he keeps the game's animation.
- The cinematic Dark Blast keeps the game's animation: its arm stays out for a second after the release, SWTOR's clip takes it back.
- With two lit sabers the clip is drawn as well.
- An effect stays on the bone that its file names. On models with a skeleton of their own the arm is aimed from 200 ms before the strike, not while it loads.

## Between the modules

| | |
|---|---|
| `xfs <classes> <letters>` | server command to one player: the classes that he has as bits, then for each power by its number a letter, `a` = he may use it, others: `expForcePermission_t` in `bg_expforce.h`. Sent when it changes. A letter that a client does not know counts as `a`; the server decides in any case |
| `cg_expforceState`, `cg_expforceCooldowns` | cgame writes them for the menus, which are another module. The first has the hash of the powers and `sv_serverid`, so that it does not count for another map; it is written again when `sv_serverid` changes, because after a `map_restart` the letters may come first. The second has the clock (0 while the game stands: alone with bots an open menu pauses it) and the ms that were left then |
| the entity of a cast | `modelindex2` 201. `torsoAnim` bit 0: another victim of the same cast; bits 1 to 5: he is stunned, rooted, slowed, hurt or healed over time, shielded by it. `eventParm` 6 (`EFS_ACTIVE`): only what lasts is left, `pos.trTime` and `pos.trDuration` say from when and how long; 7 (`EFS_RELEASE`): paid, the strike comes after `pos.trDuration`. `torsoAnim` bit 6: nothing got through. `generic1` counts the hits on the target or what a shield took, `otherEntityNum` is the first victim when it shows another one |
| `nicjk_cgext` 4 | the engine has `ExpForce_Wheel`: while it is on, the mouse goes to the wheel and not to the view. With an older engine the next and previous keys move the pick |

`xfs` goes only to clients that say that they know the powers. One that knows them but not `xfs` (a build of this branch from before it) prints
"Unknown client game command: xfs" when it comes and works as before. A client with all this on an older server shows no reasons and no grey. Builds of this branch from before
24 December 2026, 16:15, do not read the shorter names: server and players have to be on the same side of that.

## Where the numbers come from

- Times, cooldowns, costs, ranges and speeds marked `src` or `calc` were read from the records of an installed client.
- SWTOR measures distances in units of 10 m. One of them is 310 game units here; that is inferred from the sizes of the characters.
- The moments of the strikes (`release_ms`) are note 12 of the clips that the records name, read from their files. Dark Heal
  on oneself strikes 0.344 s after the cast in SWTOR, here after 0.267 as on others.
- Which sounds, when and at whom: from the records. Not taken over: the cry of who is hit and of who attacks (the voice of the species). The cinematic
  Dark Blast has no record and no sound in its file: that it has the sounds of the other Dark Blast is NicJK's choice.
- Shakes: strength and length are from the records. That a strength of 1 is a unit of the way and a degree of the angle at most, fading to the end, is NicJK's
  choice; how SWTOR draws them is not known.
- Inferred: Benevolence's light begins with its loop at 0.667 s; the first tick of Mind Crush and Crushing Darkness comes one second after the hit;
  the arcs of Lightning Strike stay as long as its clip; Disruption's flight and Force Armor's glow begin with the key.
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
- In the same way: each power with `release_ms` pays at the end of its cast and strikes at its moment, near and far; what happens to it when he is interrupted,
  blocks, dies, is stunned or teleported, also after a block, or when either leaves or the target is moved away; SWTOR's sounds and the game's never together, each once, a loop ends with the cast; one
  wave and one pair of bolts with several victims; the flight of Disruption, also after its entity is gone; the shakes only for the caster.
- Not seen or heard in the game yet: all of that.
- Not seen in the game yet: menus, bar and wheel. That the bar at y 446 is free of the game's own displays is inferred from their positions.
- Unknown: how they look with a changed `cg_hudFiles` or with much text in the chat.
- Animations. In the same way: which piece plays when, on the server and on the client, from which place and how fast; that it is set once and not in
  every frame; that the hand of the animation is the hand of the effect for every shipped power. Measured on the frames of the game with the values
  of the files: that hand reaches out at least two thirds as far as in SWTOR's animation, the arm that
  strikes is out at most 100 ms before and 65 ms after SWTOR's (moved by 120 ms either way none would gain more than 1.5 degrees), one foot at least stays
  on the ground, what is held moves, a lit saber stays out of the body, and the feet stay in the stance, but for the game's own lightning with both hands. Not seen in the game yet.

- SWTOR's own clips. In the same way, with the tables of nine skeleton files: each power on each at 20, 60 and 250 frames a second; the strike of the clip
  within 60 ms of the server's; legs and body in step; set once for each part; a second cast at once, a knockdown, death, ROTS, the switch, the powers
  switched off, a cast seen from its middle, one whose entity is gone, the game's own animation while a cast still lasts, a new cast over one that lasts, the own player, NPCs, skeletons of their own; 20000 damaged tables. The hand of the effect
  is the leading hand of the clip, or it has both, for every power but Thundering Blast (effects on both, the left one throws). Measured on the frames of one body:
  that hand is out at the strike; in Telekinetic Throw SWTOR holds it up with a bent elbow. Not seen in the game yet.

- Saber blades on `repel_radius`, in the game (one map, software timing 8 ms a frame, 720p): Tutaminis and Force Shield against an NPC with a saber. Its blade
  stops at the edge of the bubble and is thrown back. In the same way as above: from every side, through a wall not, team mates and other duels not, thrown sabers, and JK2's
  damage code. Not seen in the game yet: a thrown saber, and the JK2 saber system.
- Bots with the sets of the eight classes and of Valkorion, half an hour each: they use every power, but for three that wait for a rare moment (Saber Reflect,
  Expunge, Soul Trap) and those with `pull`.

- Blows with the saber. In the same way: the times and the damage of each, a victim who steps away, comes back or dies, Manual Block, bubbles, both kinds of
  wards, the 8 s after a block, the leap, the speed that sinks.

## Where they are not as in SWTOR

On purpose:

- No trails of SWTOR behind the blade. No cries of attacker and victim: those are the voices of SWTOR's characters, a player model has its own.
- `range`, `cooldown_ms`, damage and cost follow the records in mode 1 only, but for what is marked `nicjk` or `calc` there. What talents, gear and levels add is left out.
- An instant power strikes when the hand of its clip does. SWTOR's rules strike at the key press and only the picture comes later.
- A stun lasts shorter in the sandbox, and nobody is stunned again for 6 s.
- A saber can block some of them, which SWTOR has not.

Not known or not possible with what the game's files say:

- Two sounds that the record of Saber Reflect names (`play_weapon_lightsaber_awesomeness_left` and `_right`) are in none of SWTOR's sound banks.
- The pose of who is held by Force Stun and by Awe has only a name in the records (`DamageMind`, `DamageBlinded2`), no clip was found for it: ours is one of the game.
- `weapon_away`: Healing Trance and Disruption put away what is in slot 3, probably the off hand's weapon that a Jedi Consular has not. Left out. For Force Quake
  the moment to take it out again is a note that no clip was found to have: ours is the end of the cast.

Smaller differences that stay: Telekinetic Wave hits with its picture, not with its unseen projectile; the bolt of Thundering Blast is seen a little later than its damage.

## Not there yet

Clips for the powers that are not shipped, a clip for the victims of Force Stun and Telekinetic Throw, legs that stay in the stance while he stands and casts,
sets of quick slots for each class, a choice of the class by each
player (the set counts for the whole server), `cg_swtorForceVisuals` for other powers than Lightning and Drain,
pictures of the powers in the package that `tools/swtorfx` makes.
