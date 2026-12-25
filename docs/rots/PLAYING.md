# Playing a fighter of Revenge of the Sith

These rules apply to a character with an original body: `model rots_anakin`, `rots_obi`, `rots_dooku`, `rots_grievous`, `rots_yoda`,
`rots_mace`, `rots_serra`, `rots_cin`, `rots_darthvader`, `rots_obiold` and the variants with other clothes. Every other character plays as
before, in the same match too. The host can switch the rules off with `g_rotsCombat 0` (from the next map on).

You need `rots.dat` and the bodies, made from your own copy of the game with `tools/rots` (see [README](README.md)). A player without
the same `rots.dat` as the server gets an ordinary Jedi Academy character instead.

## Keys

The game has its own set of buttons. They lie on the keys that you use anyway:

| In the original | In NicJK | Command |
|---|---|---|
| Fast attack (X) | attack | `+attack` |
| Strong attack (Y) | second attack | `+altattack` |
| Critical attack (B) | use | `+use` |
| Jump (A) | jump | `+moveup` |
| Block (left trigger) | block or crouch | `+block`, `+movedown` |
| Force push; held: grip | push or pull; Force grip | `force_throw`, `+force_grip` |
| Force stun; for fighters of the dark side lightning | lightning or drain, held | `+force_lightning` |
| Throw the saber | change the saber style | `saberAttackCycle` |
| Heal (both sticks pressed) | Force heal | `force_heal`; ends with any other key |
| A flick of the stick: dash | Force speed | `force_speed` |
| Right stick | choose a target | hold `+rots_target` and move the mouse, or `rots_target_next`, `rots_target_prev` |
| A circle with the stick while blocking | absorb or protect, or a circle with the mouse | |

The fighter turns to the target by itself. Directions count from the camera.

## Fighting

* **Combinations.** Press the next attack while the last one is still running; there is no need to hit an exact moment. Fast
  attacks lead on to strong ones: fast, fast, strong ends in another move than fast, strong.
* **Grab:** fast and strong together, close to the enemy. Then fast, strong or push for three different ends.
* **Block:** hold it. It covers the front half. You can walk sideways and back while you block.
* **Dodge:** hold block, a direction, and jump.
* **Shunt:** tap block and push **towards** the enemy just as they strike. You lead their blade past you. Then fast or strong kicks.
  Whoever is kicked can only get away by pressing the **same** button as the attacker.
* **Trap shunt:** tap block and pull **back** as they strike. There is no answer to it.
* **Saber lock:** answer a strong attack with your own strong attack in time. Then press attack as fast as you can. The winner goes
  on with a fast or a strong attack.
* **Shots** bounce off while you look towards the shooter and do nothing else. Raise the block just before a shot arrives and it
  flies back to the shooter.
* **On the ground:** any key gets you up; press attack while you rise for a cut.
* **An enemy with little health** can be finished with the critical attack.
* **General Grievous** has two more arms. The key for throwing the saber parts them: four blades, but his Force runs down, and when it is
  empty he folds them again.
* **The rating** (the thin bar with a word above it, on the right) grows with hits and shrinks with time. When it is full it turns orange, and you
  break every block for 20 seconds.

The Force fills up again by itself.

## Computer opponents

    npc spawn rots_obi                    an enemy
    npc spawn rots_obi_ally               a friend: neither hurts the other, unless the host allows it (`g_friendlyFire 1`)
    addbot "ROTS Obi-Wan Kenobi" 5        a bot; the last number is its skill, 1 to 5

All characters are in the menu of bots too; their names begin with "ROTS". A bot with another name fights with these rules when it
has such a body. Computer opponents press the same keys as you and pay the same Force for them. Only counters come to them by
chance, as in the original.

## Trying things out

With cheats (`devmap`), on the server's console. `WHO` is a player number or the type of an NPC:

    rots                          lists the fighters and what they are doing
    rots play WHO SEQUENCE        starts a move by its original name
    rots place WHO X Y YAW        a new start at this place
    rots keys WHO 20 fast, 45 fast, 70 strong, 90 +block, 150 -block, 160 stick 180
                                  a computer opponent presses these keys at these ticks (60 a second) and nothing else;
                                  "rots keys WHO" gives the control back
    rots scene                    takes all NPCs away; new ones stand still until "rots keys" or "rots scene 0",
                                  and everybody is an opponent of everybody
    rots groups                   whom each computer fighter attacks, from which quarter and how far away
    rots log NAME                 writes every tick and every blow into tables, until "rots log";
                                  the window of the tools shows them (README.md, "Fighters")
    cg_rotsDebug 1                shows the state of your fighter and of the target
    cg_rotsDebug 2                prints every effect and sound that a move orders
    rots_shows                    lists the effects and sounds of the original that look different here, or are left out

The keys are `fast`, `strong`, `jump`, `block`, `grasp`, `critical`, `stun`, `throw`, `stick` with an angle (0 = towards the target, 90 = right,
-1000 = let go), and for tests `weak` (almost dead) and `lies` (falls down).
