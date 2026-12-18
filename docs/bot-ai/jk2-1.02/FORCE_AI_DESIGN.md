# Force in the JK2 1.02 bot AI

1.02 costs and effects come from the ported tables (`BG_JK2SetTables`, `w_force_jk2.c`); a power is used only when the
bot knows it, has a level in it, it is not in `g_forcePowerDisable`, and the bot has the 1.02 cost
(`forcePowerNeeded`). The general bot Force AI (all systems) keeps running; the layer adds the 1.02 duel and
force-fight uses below, with a shared cooldown (1.5-5 s) so a bot does not spend Force whenever it can.

| Use | When | Source |
|---|---|---|
| Protect / Rage | floored, enemy within 300 | force-fight guide: survive the fall |
| Absorb | he channels grip, lightning or drain at us (within 500, facing us) | Absorb against grips |
| Protect | health under 45 with him close (skill 2+) | |
| Pull, then strike | he is 220-520 away, ahead, not swinging (25 % per think window); strike as he arrives | pull + follow-up |
| Heal | over 350 away, health under 70 %, no swing coming | heal at a distance |
| Drain | 140-360 away, facing him, health under 70 (skill 3+) | drain at a distance |
| Speed | he gets away over 380 | pursuit |

From `Bot_JK2Tactics` (unchanged): heal when hurt and no swing close (part 8, on), push knockdowns (part 128, off).

## Round 2: Force in saber reach

- Within the bot's reach + 60 units, the other bot layers' Force is taken out of the command:
  - the force-power button and the grip, lightning and drain buttons, including held ones;
  - push, pull, mind trick and heal.
- Bot_JK2Tactics' close push and heal also stand down.
- Up close the layer itself uses only two moves:
  - a push at an enemy coming through the air;
  - a pull just after his swing ended short of us, then a strike.
- Pull at range is never used on a jumping enemy.
- Self buffs (protect, absorb, rage when floored) are unaffected.
