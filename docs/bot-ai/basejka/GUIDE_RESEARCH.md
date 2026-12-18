# Base JKA multiplayer saber combat: guide research for the bot AI

Date: 2026-12-18. Scope: Jedi Academy (JKA) multiplayer only, not JK2.
Goal: concrete, implementable saber-combat knowledge for bot AI work.

**Read this caveat first.** Three of the five requested pages could not be read. They include the two most detailed guides: the Neoseeker MP saber FAQ and the GameFAQs guide by Kaoii767. To fill the gaps, this file uses two clearly labelled supplementary web pages and a cross-check against the game code in the local source tree. Every item below says where it comes from. Items marked **[CODE]** were checked in `devojk_src/codemp/game/bg_saber.c` and `g_active.c`. That tree is an OpenJK-based mod tree, and the checked paths match base JKA logic when no mod tweak cvars are set.

---

## 1. Sources

| # | Page | Status | Notes |
|---|------|--------|-------|
| 1 | neoseeker.com ... 102292-jedi-academy-mp-saber.html | **Not read** | HTTP 403 to the fetch tool. The Wayback Machine copy was refused by the fetch tool (archive.org is not reachable from it). A plain HTTP download was blocked by the session's permission policy. |
| 2 | gamefaqs.gamespot.com ... faqs/37230 (Kaoii767, v2.2) | **Not read** | HTTP 403. Wayback was blocked the same way. Could not check pagination. A web search found no other copy. |
| 3 | jkhub.org/getting-started-with-jedi-academy/ | **Read fully** | A short "super basics" page that calls itself a work in progress. It has little saber depth. |
| 4 | jediacademy.fandom.com/wiki/Sabering_Techniques | **Not read** | HTTP 402. Wayback was blocked the same way. |
| 5 | jkhub.org/tutorials/.../npc-ai-guide-base-ja-and-base-jo-r57/ | **Read fully** | Covers single-player NPC classes and stats, not MP player technique. Useful for AI tuning ideas. |
| S1 | emperorshammer.org/university/notes.php?course=141 (Jedi Academy Primer, section 1) | Supplementary, read (only section 1 is on that page) | Gives inputs, chain limits per stance, combo patterns and style matchups. |
| S2 | thejediacademy.net/files/oldsite/stances.htm | Supplementary, read | Gives per-stance specials and rough damage. It does not say which game version, and it mentions JK2 once, so treat it as lower confidence. |
| C | Local game code (`devojk_src/codemp/game/`) | Checked | Exact trigger conditions for specials, chain limits and saber locks. |

Topics that the readable sources do **not** cover: delay swings, combo inversions, dragging or other advanced mouse technique beyond the "wiggle", detailed blocking and parry rules, kicks, most matchups versus dual and staff, and Force use in duels. These were probably in pages 1, 2 and 4. Where the code answers part of a topic, a **[CODE]** note fills the gap. Everything else is listed as an open gap in section 12.

---

## 2. Basic controls (default binds) — source S1 "Basic Moves"

- Movement: W forward, S back, A and D strafe (S1 says "turn", but in JKA A and D strafe by default). Space jumps, C crouches, and Shift toggles walk or run.
- Attack is CTRL or Mouse1. Alt attack is ALT or Mouse2. L cycles the saber style.
- A longer jump press gives a higher Force jump.
- Roll: crouch plus a direction.
- Getting up from a knockdown: hold Jump. Holding Jump plus W or S gives a kick-up (a "jump kick"). Holding a side key gives a roll.
- Wall backflip: run at a wall and press Jump when close to it.

## 3. Directional attacks (all single stances) — sources 3 ("Lightsaber combat"), S1 "Basic Attacks", [CODE] `PM_SaberAttackForMovement`

The movement keys held at the moment attack is pressed choose the swing.

| Keys + Attack | Swing (code name) |
|---|---|
| W | Overhead, top to bottom (`LS_A_T2B`) |
| A | Horizontal, right to left (`LS_A_R2L`) |
| D | Horizontal, left to right (`LS_A_L2R`) |
| W+A | Diagonal down, top right to bottom left (`LS_A_TR2BL`) |
| W+D | Diagonal down, top left to bottom right (`LS_A_TL2BR`) |
| S+A | Diagonal up, bottom right to top left (`LS_A_BR2TL`) |
| S+D | Diagonal up, bottom left to top right (`LS_A_BL2TR`) |
| S only | A back attack if an enemy is behind you (section 6). Otherwise an overhead. |
| No keys | Overhead (`LS_A_T2B`) |

- S1 says left-side swings are faster but do less damage, and right-side swings are slower but do more damage. This is a player observation and was not checked in code.
- Bot use: the swing direction is a pure function of the move keys, so a bot chooses a swing by choosing `forwardmove` and `rightmove` on the frame it presses attack.

## 4. Stances, chains and combo limits

### 4.1 Stance traits

| Stance | Source and claim |
|---|---|
| Blue (fast) | Source 3: least damage per swing but quick. S1: fastest; short range; red or yellow can knock its saber away; chain limit of 7 swings. S2: about 20–35 per hit; often used as a finisher or as a counter to red. |
| Yellow (medium) | S1: balanced; chain limit of 5; good against single sabers; weak against dual and staff; red can knock its saber away. S2: about 60–70 per hit; lower block chance; the best counter to red. |
| Red (strong) | Source 3: most damage and most range on some swings, but slow, which leaves you open longer. S1: long range; can deal damage "without a hit"; yellow can hit you during red's recovery; needs good timing. S2: about 80–100 per hit. |
| Dual | Source 3: switching to one blade gives the fast (blue) style. S1: endless chains, strong defence, short range, good against staff. |
| Staff | Source 3: switching to one blade gives the medium (yellow) style. S1: endless chains, attacks while still blocking well; weak against other staffs and skilled single or dual users. |

### 4.2 How to chain — source S1 "Basic Combos"

- Hold attack and start the next direction before the current swing ends.
- Think of the directions as a 3x3 grid: WA W WD / A (centre) D / SA S SD. Three useful patterns:
  1. The same swing twice, then a neighbouring direction. Example: D, then SD, then SD.
  2. Three neighbouring cells in a line. Example: WD, D, SD.
  3. Out and back. Example: WD, W, WD.
- Any chain can be cut short. Swapping A and D mirrors a chain.
- Yellow example of 5 swings: WA, WD, WA, WD, WA.
- Counter: every chain leaves you open at its end, red most of all. An opponent who knows the chain can punish it during or after.

### 4.3 Chain limits as coded — [CODE] `PM_SaberKataDone`

- **Dual and staff:** no chain limit at all ("infinitely chain").
- **Blue:** for the six diagonal and horizontal swings, the chain may break after 5 or more swings (random roll). W and S overheads have no cap in this function.
- **Yellow:** the chain breaks after a random 2–5 swings. Diagonal and horizontal swings use a tolerance of 3.
- **Red:**
  - Going from idle into an attack, the chain stops after a random 0–1 extra swings.
  - With more than a random 2–3 swings, the chain stops.
  - After the first swing, the next direction must continue the momentum, meaning a chain angle between 135° and 215°, or the chain stops.
  - A perfect 180° reversal (for example W then S, or WA then SD) may chain at most 2 swings. Other momentum-continuing swings may chain at most 3.
- Bot use: red bots should plan 2–3 swing chains, each roughly opposite the last. Yellow bots should plan 3–5. Blue bots can plan 5 or more. Dual and staff bots can chain freely.

## 5. Special moves (forward, jump and crouch combos)

| Move | Style | Inputs | Source | Use / counter |
|---|---|---|---|---|
| **Lunge** | Blue (and dual) | Crouch + W + Attack on the ground. | S1, S2 "Forward Lunge" | Fast surprise attack or finisher. S2 gives about 30–40 damage. |
| | | **[CODE]** Must be ducked, on the ground, not mid-swing (`weaponTime <= 0`), and have enough Force. Also works for **dual and staff**. Costs Force. | | |
| **Yellow flip ("forward flip, downward hack")** | Yellow | W + Jump + Attack with the enemy about 3 saber lengths ahead. | S2 | Very strong (S2: 65–90 damage) but has a long recovery. If it is dodged you are wide open. S2 advises using it rarely. |
| | | **[CODE]** Fires only while rising (vertical speed above 100) and within 32 units of the ground. In practice, press Attack within the first instants of a W+Jump. Costs Force. | | |
| **DFA (Death From Above)** | Red | W + Jump + Attack. | S2 (no detail); [CODE] | S2 calls it one of the deadliest attacks "if used right" and gives no detail. |
| | | **[CODE]** Same trigger window as the yellow flip: vertical speed above 100 and ground distance under 32. Costs Force. | | |
| | | Open: counters and recovery timing were not in the readable sources. Inference only: the long recovery makes a whiffed DFA a punish window. | | |
| **Dual / staff jump attack** | Dual, staff | W + Jump + Attack. | [CODE] `PM_SaberJumpAttackMove2` | Needs to be on the ground or within 40 units of it, not rising downward, not mid-swing, and enough Force. |
| **Staff backflip attack** | Staff | S + Jump + Attack. | [CODE] `PM_SaberBackflipAttackMove` | Needs Force Jump level 2 or higher and the same "not mid-swing" checks. |
| **Cartwheel / aerial** | All single stances | Side key (A or D) + Attack + Jump together; a running start is allowed. | S1 "Cartwheel" | Evasive repositioning. |
| | | **[CODE]** Fires when vertical speed is above 20 and ground distance is under 70, which means right after jump start. Costs Force. Sets a side velocity of 190 and gives an aerial flip (`LS_JUMPATTACK_ARIAL_LEFT/RIGHT`). | | |
| **Butterfly** | Staff | Side key + Jump + Attack (the staff gets this in place of the cartwheel). | [CODE] | Gives `LS_BUTTERFLY_LEFT/RIGHT`. Costs Force. Mod servers can disable cartwheels, but the staff butterfly still works. |
| **Katas** | All | Attack + Alt Attack. | S1 "Other" | S1 says not to use them against skilled players. The SP NPC guide (source 5) notes boss NPCs evade player katas. |
| **"Specials" in general** | — | Usually W + Attack + Jump. | S1 | S1 says they are high risk against skilled players and "nearly useless" for single blade. |
| **Stab down** | All | W + Attack over a knocked-down enemy. | [CODE] `PM_CheckStabDown` | Finishes a downed opponent. Costs Force. |

Secondary styles (dual on one blade, staff on one blade) have `noSpecials` set in code, so none of the specials above fire in those styles **[CODE]**.

## 6. Back attacks — source S2, [CODE] `PM_CanBackstab`

- Input: S + Attack with an enemy directly behind you (S2).
- Blue: a backstab thrust. S2 says about 30 damage, 60 or more if the target is pinned against a wall. It is good against chasers but needs precise timing.
- Yellow and red: a wide backward swing. S2 gives 60–120 damage for yellow. Recovery is slow, so S2 advises moving at once if it misses.
- **[CODE]** Yellow and red use `LS_A_BACK`, or `LS_A_BACK_CR` when crouched. Blue, dual and staff use `LS_A_BACKSTAB`, except that a staff with jump held does the backflip attack instead.
- Bot use: when the threat bearing is about 180° and close, use S + Attack without turning around.

## 7. Mouse-dependent techniques (flagged)

- **Wiggle / poke** — **MOUSE-DEPENDENT.** Red D swing; move the mouse quickly back and forth at the peak of the swing (source 3). It works because the blade's damage trace follows the view turn. Some servers consider it cheap.
- **Fan** — keyboard alternation, not mouse. Yellow, blue, dual or staff alternate A and D swings quickly. It can be chained and lets you retreat fast (source 3).
- **Aim** (source 3 lists "wiggle, poke, aim, fan" as techniques some servers ban) — **MOUSE-DEPENDENT.** Turning the view during a swing to steer the blade into the target.
- Core principle (source 3): keep your blade in the opponent during your swing while staying out of theirs. That takes aim (mouse), timing and footwork.
- Dragging, delay swings and inversions are not described in any readable source. They were probably in the unread pages, and all of them involve view turning during swings (**MOUSE-DEPENDENT**).
- Bot use: a bot can imitate these by changing its view yaw or pitch during the active frames of a swing, so the trace sweeps through the target.

## 8. Saber locks — [CODE] `g_active.c` (no readable guide covered them)

- How to win: **tap Attack repeatedly.** Each *new* press (attack down this frame, up last frame) counts once per server frame. Holding the button does nothing.
- Lock strength per press: blue 1, yellow / dual / staff 2, red 3. Force Rage adds 1 + the Rage level. Saber `lockBonus` adds more. `g_saberLockRandomNess` adds a random amount.
- The Saber Offense level also adds strength (in `PM_SaberLocked`).
- Bot use: in a lock, the bot should toggle attack on and off every frame, not hold it.
- SP NPC data (source 5): after a won lock, Desann and Luke follow up 66% of the time, Tavion 33%, others 15%. NPC Evasion is the chance to escape locks.

## 9. Matchups and footwork

- Red vs yellow: yellow is the counter (S2, S1). Yellow hits during red's recovery (S1). S2 claims yellow kills in about 3 hits, while red lands 1–2 per swing if it survives.
- Blue vs red: blue works as a counter to red and as a finisher (S2).
- Yellow vs dual or staff: weak (S1).
- Dual vs staff: dual is good against staff. Its crossed blades can one-shot at the head (S1).
- Staff vs staff: weak (S1). Staff vs a skilled single or dual user: weak (S1).
- Single vs dual: a single-blade user who knows the matchup beats dual's short range (S1).
- Play styles (S1 "Basic Tactics"):
  - **Stalker:** waits for a missed swing, then hits the back or legs.
  - **Jumper:** jumps to pull the opponent out of position. It becomes predictable if repeated.
  - **Basher:** high attack volume to cause panic. Suits staff because of its strong blocking.
- Footwork: retreat with the fan (source 3). Keep your blade in the opponent and stay out of their swing arc (source 3).
- The readable pages give no distance numbers.

## 10. Force in saber duels

- Not covered by the readable MP sources.
- From the SP NPC guide (source 5), as ideas for bot behaviour:
  - Jedi of ENSIGN rank and above use a Force attack (Saber Throw, Grip, Lightning or Pull) 50% of the time.
  - LT and above throw the saber the other 50% of the time.
  - NPCs at higher ranks follow a parry with a fast (blue) attack.
  - "Aggression" builds during a fight and drives style changes, taunts and Dark Side use.
- **[CODE]** Every special in section 5 drains Force (`BG_ForcePowerDrain`, using the `SABER_ALT_ATTACK_POWER_*` costs). The bot must check that it has enough Force before attempting one.

## 11. Blocking and parry

- The readable sources only say that the staff blocks well while attacking (S1) and that yellow has a lower block chance than blue (S2).
- Source 5: boss NPCs recover quickly from parries and guard breaks, and Desann's parry recovery is 1/4 of normal.
- No player-side block mechanics were found. Code study of `w_saber.c` is needed: `WP_SaberCanBlock`, `saberBlocked`, and how bounces and `PM_SaberInBounce` feed back into chains.

## 12. Gaps to close later

- Pages 1, 2 and 4 are unread. A person could save them from a browser, or someone could allow the download in this session, and they could then be processed the same way.
- Delay swings, combo inversions and dragging are not covered.
- Kicks are not covered. Base MP has no simple kick button for a single saber. The alt-attack behaviour per saber type needs a code check.
- Inputs for the dual-to-blue and staff-to-yellow switch are not given. Source 3 only says the result is blue or yellow.
- DFA counters and timings are missing.
- Matchup tables are thin, especially versus dual and staff.
- Force use in duels (push, pull, grip, lightning, speed, absorb, protect, saber throw) is not covered by the MP guides.
- Blocking and parry rules are not covered.

## Guides read in the browser (GameFAQs Kaoii767 v2.2, Neoseeker)

Read on 2026-12-18 in the built-in browser.

| Guide | Status |
|---|---|
| GameFAQs, Kaoii767 "Multiplayer Saber Combat FAQ" v2.2 (2006), faqs/37230 | Read in full. It is one page (no `?page=N` links); text mode ends with "- End -". |
| Neoseeker, faqs/102292 "Jedi Academy MP saber" | **Could not be read.** The site shows a Cloudflare "Security check" (HTTP 403) that did not clear after about 20 seconds. Bot checks are not bypassed, so nothing from it is here. |

Everything below comes from the Kaoii guide, paraphrased. It is one experienced duellist's opinion from the 1.01 era. Treat it as a hint and check it against the code (sections 3 to 8 above) before a bot relies on it. Where the guide's input for a special move differs from section 5, the code wins.

Notation: F = forward, B = back, L/R = strafe left/right, FR = forward+right diagonal, BL = back+left diagonal, and so on. "Attack" = primary attack, "Alt" = alternate attack. A combo is a chain of attacks with a new movement direction per swing.

### G1. General rules from the guide

- **"Do not spin"** (mouse): most combos need the view to stay steady. Turning the view during a counter or diagonal counter breaks the chain and leaves the user open. A little spin is allowed in a few places, marked below. **Mouse-dependent.**
- **Every combo can be mirrored** (start left instead of right). The guide says right-side swings do more damage and left-side swings block and parry more.
- Do every combo three ways: running, walking and crouching. Crouching protects the area below the waist.
- **Never kata** (Attack + Alt) in any stance. It costs about 50 Force points, the user stands still, and the end of it is wide open.
- Never taunt in a fight; it leaves you open.
- **The end of a combo is the weak point.** Against any long chain (red especially), defend until the last swing, then attack. This rule is repeated in nearly every matchup.
- **Predictability is the main way to lose.** Vary combos, standing and crouching, and the timing of the style switch.
- Short hilts (Reborn style) look shorter but the guide says hilt and colour change nothing else.

### G2. Single saber, per stance

**Common to the single stances**

| Move | Input in the guide | Guide's verdict |
|---|---|---|
| Backstab | enemy behind, B + Attack | Weak on single; leaves you open. |
| Death From Above | F + Jump + Attack (enemy in front) | Do not use. Rarely hits and leaves you open on the ground and in the air. |
| Kata | Attack + Alt | Never. Costs about 50 Force. |
| Cartwheel | L, R or a diagonal + Attack + Jump | Useless alone. Branched off a combo swing it gets a saber trail and becomes a real attack (see G2 red Combo A). |

**Yellow (balanced)**

- Strengths: balanced attack and defence; a combo that beats weak and middling staff users; jump backstabs (expert only).
- Weak against dual sabers.
- Combos:
  - **Forward diagonal combo**: FR Attack, then FL Attack (or the reverse). Good on staff, but it leaves single yellow open.
  - **Diagonal counter**: FR Attack, then BL Attack. Defensive. No spinning.
  - **Counter** (also called fan, slice, spam or sweep): L Attack, then R Attack. On yellow it is mainly for fighting a staff user without risking red. No spinning.

**Blue (fast, weak, short range)**

- **Lunge**: crouch + F + Attack. The main reason to use blue. It is fast, strong and beats almost every special move (twirls, butterflies, katas). Limits: it costs some Force; you cannot steer once it starts (you get what is in the crosshair); during it the sides and back are open, and at the end the front is open. Use it sparingly against good players.
- Backstab and kata: useless (the kata is the worst one, standing still and costing half the Force pool).
- Counter (L Attack, R Attack): as on yellow, but faster timing makes it harder to do without spinning.
- Diagonal counter (FR then BL): very hard without spinning on blue; the guide does not recommend it.

**Red (strong, slow, long reach)**

- Strengths: very strong hits and many combos. Weaknesses: slow; each swing leaves you briefly open; all its special moves are useless.
- **A red chain lasts at most three swings.** This matches the code limit in section 4.3.
- The guide sorts red chains into three shapes:
  - **Diad**: two swings in one direction, then one in a neighbouring direction; or one swing each in two neighbouring directions.
  - **Triad**: three swings walking round the circle of directions, for example R, then FR, then F.
  - **Rotating**: A, then B, then back to A.
- The three basic red combos follow. The guide shows them as ASCII direction diagrams; the directions below are read off those diagrams, so they are interpreted rather than stated in words.

| Combo | Main (triad) form | Other forms ("inversions") | Use |
|---|---|---|---|
| A (easiest) | BR, BR, then R | BR, BR; or BR, then R. **Aerial**: hop (a jump with no Force), start the combo at the start of the jump and carry on after landing. **Mirrored cartwheel**: BL once or twice, then cartwheel (two cartwheels after one BL, one after two BL, because of the three-swing limit). | Best against dual and staff. In the air, aim the back-diagonal swings a little high; it often disarms. A cartwheel off the chain that hits is often a one-hit headshot. |
| B | R, R, then FR | R, R; R then FR; FR, FR | Good against any saber; good disarm rate. With a wiggle (G6) during the strafe swings it does big damage. |
| C (hardest) | FR, then F, F; or FR, then F, then FL (right side to left side) | FR, FR; FR then F; F, F; FL, FL; FL then F. **Aerial 1**: hop forward (double hop for speed), R, then FR, then F. **Aerial 2**: hop forward two or three times, F, F. | All-round; used against dual aerial diagonal counters. |

- Bug the guide uses: change the strafe key in the middle of the BR swing of Combo A. The body sways and the saber moves with it, doing a little more damage.

### G3. Dual sabers

- **Defensive weapon.** The guide's main idea is to treat both blades as a shield: blocking the opponent's swings deals damage as a side effect ("side-damage" or "deflection damage"). Attacking recklessly with dual sabers is suicidal.
- Strengths: highest defence in the game; switch to single blue and lunge; combos that never end; frequent random headshots; a strong but risky backstab.
- Weaknesses: very short reach; a little below-average damage; useless butterfly and twirl.

| Move | Input in the guide | Verdict |
|---|---|---|
| Twirl | crouch + F + Attack | Avoid. Costs a lot of Force and leaves the back open. |
| Butterfly | the guide writes B + Attack with the enemy behind; check this against the code in section 5 | Misses about 90% of the time and costs Force. |
| Kata | Attack + Alt | Turning during it sweeps the blades round and kills what they touch. The guide calls it cheap. Not to be used by our bots (G1); for the counter, see G7. |
| Cartwheel | L, R or diagonal + Attack + Jump | Useless alone; see the cartwheel counter. |
| **Counter** | L Attack, then R Attack | Very defensive. Do it crouched to cover below the waist. No spinning; with a little spin it creeps forward. |
| **Forward diagonal combo** | FR Attack, then FL Attack | Good for starting spins. **Do not use it against single**: the blades go up and the front opens. |
| **Diagonal counter** | FR Attack, then BL Attack | The main dual combo and the source of most headshots. Jumping into it (aerial) aims it at the head. No spinning. |
| **Cartwheel counter / sustained cartwheel** | any strafe or diagonal Attack, then cartwheel, then cartwheel the other way, and so on | A cartwheel off a combo swing has a trail and does damage. With dual sabers the chain never ends, so you can cartwheel back and forth. Forward diagonal cartwheels add speed, and you can hop off a cartwheel. |

- Chaining: you can switch from counter to forward diagonal and back without turning, which helps to outmanoeuvre.
- If your blade is knocked aside (an "open point"), backflip out at once.

**Dual to single blue (style switch)**: press the saber-style key. The guide does not name a special key combination: it is just the normal style-change bind (the author used the mouse wheel). In the dual-sabers-as-blue state you cannot kata or cartwheel, and the running forward attack swings to the right instead of straight ahead.

**Double lunge**: lunge (crouch + F + Attack) in blue, and **the moment the lunge starts, switch style back to dual**. Both blades are out during the lunge: more damage and slightly harder to hit while you are open. Rules: when a dual user lunges, it should always be a double lunge; and switch to blue and lunge at once, so the blue stance never warns the opponent. Use blue for nothing but lunges.

### G4. Staff

- **Offensive weapon.** Every staff swing also blocks a little and can push the opponent back. The combos never end. Staff aims slightly low, which hits standing dual users below the waist.
- Weaknesses: useless kata, backstab and twirl; struggles against skilled single and dual users; staff mirror matches are chaotic.

| Move | Input in the guide | Verdict |
|---|---|---|
| Twirl | crouch + F + Attack | Useless. |
| Kata | Attack + Alt | The worst kata. |
| Backflip attack | B + Attack + Jump | For show; no damage. |
| **Butterfly** | F + Attack + Jump | Strong and cheap in Force, but good players expect it. Use it only to punish a move that keeps the opponent in place: a kata or a twirl. |
| Ground butterfly | not given (the author refuses) | A one-hit-kill trick. Its only warning: **a backflip followed by a run at you.** |
| **Counter** | L Attack, then R Attack | Main pressure combo; no spinning. |
| **Forward diagonal combo** | FL Attack, then FR Attack | No spinning. Branch it into the counter for mobility and offence together. |
| **Diagonal counter** | FR Attack, then BL Attack | Defensive; no spinning. |
| **Aerial combo** | Hold a strafe or diagonal key (not straight F or B) and attack twice. On the second swing, jump and turn, then on landing continue with a combo that follows from that swing. | Rarely used, so opponents do not expect it. Partly **mouse-dependent** (the turn). |

**Staff to single yellow (style switch)**: the normal saber-style key. In the staff-as-yellow state you cannot kata or cartwheel. **The running forward attack becomes a left strafe swing**, so you can run straight at someone and swing to the side.

**Transitions (the guide's most important staff trick)**: switch style in the middle of a swing. The guide says this disrupts the opponent's swing, making their blade briefly harmless, throws off almost any combo, and even gets through katas and butterflies in progress.

| Transition | How | Best against |
|---|---|---|
| Yellow transition | In single yellow, start a combo as you would on staff; just before the swing lands, switch to staff. | Staff and dual (high deflection rate). |
| Staff transition | Start the combo on staff; in the middle of the swing, switch to yellow. | Single red (deflects it better, though it does less damage). |
| Transition block | When the opponent switches style for a transition, do the same transition just after they switch. | Staff mirror. |

- Staff rules: no kata, no twirl, no taunt; butterfly only when called for (see G7); use yellow only for transitions; **transition often**.

### G5. Movement and acrobatics

| Technique | Input | Use |
|---|---|---|
| Force jump | any direction, hold Jump | Slowest jump; the character rolls in the air. |
| **Half-Force side roll** | L or R, then press and hold Jump only until the roll starts, release, and start the combo in the air | Hard timing: release too early and it becomes a hop; too late and you fly over the target. It looks like you will jump over them, adds speed, and a combo started in the air drags the blade from head height down, with a high headshot chance. |
| **Hop** | any direction, tap Jump (no Force) | The most important jump. Hops in a row are faster than running. A combo started in a hop hits harder on landing. You can hop off a cartwheel or a wall. |
| Force-saving jump | jump in a direction, release the direction key once the jump starts | Faster and cheaper than a Force jump. The easiest base for a delay swing. |
| Wall run (side) | run along a wall, strafe towards it, Jump, Jump again | Not useful in duels; you are easy to hit. Press Jump twice to flip off. |
| Wall flip | wall on one side, strafe into it + Jump | Can be used to delay a swing. |
| Wall run (forward) | run into a wall, Jump twice, Jump again to flip off | Only useful for a delay swing. |

**Delay swing** (single): a swing whose hit is held back for a moment, so it fools the opponent's timing or makes a chain last long enough to connect. Simplest way: a Force-saving jump, then F + Attack just before landing. The blade seems to hang before it lands. Works in any direction and can start a combo.

### G6. Mouse-dependent techniques (flagged)

- **Wiggle**: shake the view left and right quickly during a swing so the blade passes through the target several times. Works on all sabers. Needs a very high mouse sensitivity. Hits several times instead of once. **Mouse.**
- **Spin**: turning during a combo. It breaks counters and diagonal counters, but a little spin is wanted in some answers ("crouch counters with some spin") for extra damage. Spinning a dual counter moves you forward. **Mouse.**
- **Poke**: named but not explained.
- Aim: the cartwheel and lunge go where the crosshair points; red Combo A in the air should be aimed slightly high. **Mouse (aim).**

### G7. Matchup tables (what to do when the opponent does X)

**Single vs single**

| Opponent does | Answer |
|---|---|
| Lunges | On red: switch to blue at once and counter. On yellow: crouched counters. |
| Blue kata | Lunge (they stand still). |
| Yellow kata | Blue or yellow counter, or red forward swings timed to land at the end of the kata (a delay swing helps). |
| Red kata | From red: lunge with blue. From yellow: crouched counters with plenty of spin. Hit at the end of the kata. |
| Attacks in blue | Switch to yellow and counter. |
| Attacks in yellow | Red diad combos or yellow counters. |
| Attacks in red | Red combos; rarely, blue or yellow counters as a surprise. Defend until their chain ends, then hit. |

**Single vs dual** (the guide calls it single's easiest fight: longer reach, and red swings are hard for dual blades to deflect)

| Opponent does | Answer |
|---|---|
| Spun kata | Keep away until the very end (the blades can no longer hit), then lunge. If not spinning, assume they will spin when you come close; still wait for the end. |
| Twirl | Get behind them (any other side risks being deflected and taking side-damage), then lunge. |
| Butterfly | Step aside. If they repeat it, a red forward swing as they come in. |
| Counter | Varied forms of red Combo B. |
| Aerial diagonal counter | Aerial forms of red Combo C. |
| Lunge | Switch to blue and hit their sides or back; on yellow, crouched counters with some spin. |

**Single vs staff** (use red or yellow; crouched blue counters with heavy spin only against weak staff users)

| Opponent does | Answer |
|---|---|
| Butterfly | Watch for the warning (a few steps back, a backflip). **A forward attack** breaks the butterfly and leaves their blade nearly harmless. |
| Twirl | Blue lunge, or red forward swings. |
| Backflip attack | Ignore it; countering only risks you. |
| Ground butterfly | Forward attacks, as against a normal butterfly. |
| Counter / fan | Red Combo B, mixing its forms. |

**Dual vs single** (the guide calls it dual's hardest fight: red outreaches dual)

| Opponent does | Answer |
|---|---|
| General | No forward diagonal combos (front opens). Try both diagonal counters (more headshots) and plain counters. Avoid backstabs; always face the opponent. |
| Red combos | Wait for the last swing, then counter, or lunge to try to disarm. |
| Yellow counters | Crouched counters. |
| Kata | Wait for the end, then counter or double lunge. |
| Lunge | Counters into their sides or back. |
| Death From Above | Crouched diagonal counters, or a double lunge. |

**Dual vs dual**

| Opponent does | Answer |
|---|---|
| General | Watch for "open points" (a chain ends or turns). Mix in aerial diagonal counters for headshots. Standing dual users are open below the waist: if they stand, crouch every combo; if they crouch, alternate one swing standing, one crouched. |
| Counters standing | Crouched counters with a little spin, or aerial diagonal counters. |
| Counters crouching | Alternate crouched and walking counters; maybe an aerial. |
| Diagonal counters | If they stay in place waiting for you: double lunge. If they move: an aerial counter (not a diagonal one). |
| Aerial counters | They repeat until it lands; read the pattern and double lunge the next one. |
| Kata | Wait until the last moment (so they cannot spin it at you), then double lunge. |
| Butterfly | Double lunge. |
| Switches to blue | Stay in dual and use mixed counters; a lunge or double lunge is coming. |

**Dual vs staff** (the guide calls it dual's easiest fight: staff has to attack into the dual user's defence)

| Opponent does | Answer |
|---|---|
| General | **Always crouch your combos.** Crouched diagonal counters wreck a standing dual user. No kata, butterfly or twirl. Aerial attacks work well. |
| Crouched diagonal counters | A running forward attack, or a double lunge. |
| Counters | Diagonal counters (best) or plain counters. |
| Butterfly | Double lunge, or step aside. |
| Kata | Expect a roll into a stab at the end; double lunge it. |
| Backflip, then runs at you | Ground butterfly warning: back off and let them throw a few combos before closing in again. |

**Staff vs single** (the guide calls it staff's hardest fight)

| Opponent does | Answer |
|---|---|
| Red combos | Wait for the end of the chain, then a diagonal counter. |
| Yellow counters | Crouched counters with some spin. |
| Switches to blue | Chase and use any counter. |
| Lunge | Move to their side or back, then a diagonal counter. |
| Death From Above | Crouched diagonal counter. |
| Yellow or blue kata | Butterfly. |
| Red kata | Wait for the end, then diagonal counters. |

**Staff vs dual**

| Opponent does | Answer |
|---|---|
| Combos while standing | Crouch every combo (staff aims low and dual waists are open). |
| Combos while crouched | Alternate one swing standing, one crouched. |
| Nothing works | Butterfly, as a last resort, not repeatedly. |
| Kata | Wait for the end, then butterfly. |
| Twirl | Butterfly. |
| Roll stab | Move to one of their sides, then crouched diagonal counters. |
| Switches to blue | A lunge or double lunge is coming in a moment; stay on their side and close in. |
| Butterfly | Step aside; if they repeat it, butterfly back. |

**Staff vs staff**

| Opponent does | Answer |
|---|---|
| General | Transition a lot; it throws off most staff combos. |
| Counter | Transitions. |
| Diagonal counter | Transitions that start with a diagonal swing. |
| Butterfly | Butterfly back, or a transitioned butterfly. |
| Twirl or kata | Butterfly. |
| Switches to yellow | They are setting up transitions: do a transition block (G4). |
| Backflips | Ground butterfly likely: stand back a few seconds, then come back in. |

### G8. Blocking, parry, locks and Force in this guide

- Blocking and parry: only indirect facts. Dual sabers deal damage by blocking; staff swings block a little while attacking; left-side swings parry more and right-side swings hit harder; red swings are hard to deflect; aiming red back-diagonal swings slightly high disarms often; transitions disrupt the opponent's swing.
- Disarm: red Combos A and B and a lunge are named as disarm tools.
- Saber locks: not covered.
- Force in saber fights: only Force costs. Kata about 50 points; blue kata half the pool; lunge some; twirl a lot; butterfly a lot on dual, little on staff; Force jumps cost Force, hops cost none, and the Force-saving jump costs less. The guide's key setup binds Force Push, but it gives no push, pull, grip or other Force tactics.

### G9. Beginner mistakes named in the guide

- Using katas, Death From Above, twirls, backstabs and (on dual) the butterfly.
- Repeating the butterfly; good players expect it and punish it.
- Turning the view during counters, which breaks the combo.
- Attacking during the opponent's chain instead of waiting for its end.
- Fighting a staff with blue, or using blue on dual for anything but lunges.
- Standing during dual combos (open below the waist).
- Force jumping where a hop would do (slower and costs Force).
- Being predictable: the same combo, the same timing, a slow switch before a lunge.
- Taunting during a fight.

### G10. What this adds to section 12 (gaps)

- Closed: the dual-to-blue and staff-to-yellow switch is the ordinary style key. The useful tricks are the double lunge and the mid-swing transitions.
- Closed in part: matchup tables for dual and staff, and some DFA answers (crouched diagonal counter, double lunge).
- Still open: Force tactics in duels, saber locks, exact block and parry rules. Neoseeker could not be read.
