# "JK2 School of Self Defence": video and guide analysis for bot AI

Research date: 2026-12-17. Subject: the YouTube channel "JK2 School of self defence" (https://www.youtube.com/@jk2schoolofselfdefence984). Its videos teach Jedi Knight II: Jedi Outcast multiplayer 1.02 saber combat. This document is input for the bot AI of the NicJK engine fork, which contains a port of the original JK2 1.02 combat code.

Ground rules used in this document:
- "Read" means that the text (description, transcript, on-screen caption or guide page) was actually retrieved. The **Accessible material** column says per video what that was.
- No video was watched in full as a moving picture. For five videos I sampled still frames from the YouTube player at fixed steps and read the burned-in captions and labels on them. This is stated per video. Fighting that happens between the sampled frames was not seen.
- Timestamps are given only where they come from a transcript line or a sampled frame. Frame-sampled timestamps are accurate to about +/-1.5 s (force-fight video) or +/-2.5 s (techniques video).
- Exact inputs are given only where a source states them. Inputs inferred from the original game code, or from general knowledge of the original game, are marked **(inferred)** and have to be checked against the fork's ported `bg_saber.c` / `bg_pmove.c` / `w_force.c`.
- Player names that appear on screen or in forum posts are left out on purpose.

---

## 1. Sources and access limitations

### 1.1 Sources that were read

| # | Source | How it was accessed | What it gave |
|---|---|---|---|
| S1 | Channel `/videos` and `/playlists` pages | HTML (YouTube consent declined) | 10 videos, no public playlists. Channel description says the channel will cover "all the facets of JK2 1.02's amazing lightsaber combat" and links the wiki http://jk2saberguide.wikia.com |
| S2 | Watch page of each video | HTML `ytInitialPlayerResponse` | Title, upload date, length, view count, full description, whether caption tracks exist |
| S3 | YouTube "Show transcript" panel | Built-in browser | Full transcripts of 4 videos: Introduction (en-GB manual track), Basics #1 (manual EN), Basic red (manual EN), A little update (auto-generated) |
| S4 | Still frames from the YouTube player | Built-in browser, paused player, set times | Burned-in captions and labels in 5 videos (see table 2) |
| S5 | Comments under Basics #1 (first ~20 threads) | Built-in browser | No technical additions from the author. One viewer asks which keys make chains, unanswered. Not used further |
| S6 | Wiki "JK2's complete guide to the lightsaber" (jk2saberguide.wikia.com, 2015), Wayback Machine copies | Pages *Main/JK2's complete guide*, *Terminology*, *The basics of sabering*, *Cutting with the saber* (edit view), *Basic defence* (edit view), two *File:* video pages | This is the written guide that goes with the channel. It is the main source for inputs and damage numbers |
| S7 | jk2.info forum, "Tutorials" board (f=44), Wayback copy of 2021-03-03 | Topic list | Topic titles of the channel author's written tutorials. The video descriptions point to them (see 1.2) |
| S8 | jk2.info "A little guide to force fights in 1.02" (t=246), Wayback copy of 2016-04-20 | Full thread | Force-fight (FF/PP) mechanics: pull/push/kick rules, rage/protect, community restrictions, damage tips |
| S9 | jk2.info "Boot vs noc in extreme detail #1" (f=35), Wayback copy | Thread | Only says the force-fight video was posted there. No technical content |
| S10 | Web search results (JKHub, Mix'n'Mojo) | Search snippets only | Secondhand summary of a JKHub thread, "A look at JK2 1.02's combat system / promotion for new players". The thread itself is behind a bot-verification page and was **not** read |

### 1.2 Sources that could not be read

- **Captions of 6 videos.** These videos have no caption tracks: A taste of common techniques, the three Intersections examples, FF example and the force fight video. Their burned-in text was read from sampled frames only.
- **YouTube timedtext URLs** returned empty bodies (they need a session token). All transcripts came from the in-page transcript panel instead.
- **jk2.info topics the videos point to.** These were not found in the Wayback Machine (availability API and CDX returned nothing), and jk2.info is now a parked domain:
  - "An explanation of JK2's blocking system in 1.02" (t=129)
  - "A continued explanation of 1.02's blocking system" (t=606)
  - "Intersecting swings in 1.02 (some fun saber counters)" (t=203, the reference of the three Intersections videos)
  - "Keybinds, gameplay, and more" (t=719)

  The blocking and intersection rules are therefore only known from the wiki summary (S6) and from the video titles.
- **Wiki sub-pages that were never written.** The wiki links "Advanced swordplay", "Independent chains", "Riposte chains", "Transition ripostes", "Intersecting attacks", "Multiple hits", "Strong of the blade" and "here" (coverage) to empty pages. Only the summaries on *Cutting with the saber* and *Basic defence* exist.
- **jkhub.org threads** (5325 promotion thread, 5642 manual-block mod thread) are behind a Cloudflare bot check. It was not bypassed.
- **Topics with no material in any source.** These requested topics did not appear in anything read: strafe jumping, circle strafing, rotational DFA ("RDFA"), force speed, force absorb details, force lightning tactics beyond etiquette, saber throw tactics beyond etiquette. They are listed under open questions.

---

## 2. Video inventory

Dates are upload dates from the watch-page metadata (publishDate). All 10 videos are on the channel's /videos tab. The channel has no public playlists.

| # | Video | Date | Length | Accessible material |
|---|---|---|---|---|
| V1 | [A complete guide to the lightsaber in Jedi Outcast 1.02: Introduction](https://www.youtube.com/watch?v=qeflZKDlhxo) | 2015-02-15 | 2:16 | Description. **Full transcript** (manual en-GB plus auto). YouTube auto-generated chapters only ("When did Jedi Outcast come out?") |
| V2 | [A complete guide to the lightsaber - A taste of common techniques](https://www.youtube.com/watch?v=M3R_rM2Gdrg) | 2015-02-27 | 2:30 | Description. No captions. **On-screen technique labels** read from frames sampled every 2.5 s between 0:05 and 2:27 (labels are partly covered by the player overlay). Wiki file page (S6) with the same description |
| V3 | [Basics #1: Basic offense and chains in the blue and yellow styles](https://www.youtube.com/watch?v=Ju6trNRHqOQ) | 2015-03-14 | 3:20 | Description. **Full transcript** (manual EN). Comments |
| V4 | [Basic red and comboing](https://www.youtube.com/watch?v=JxNUJiaACXI) | 2015-05-17 | 2:06 | Description (which adds rules for blue and yellow). **Full transcript** (manual EN) |
| V5 | [A little update](https://www.youtube.com/watch?v=Aeea9sUz1PE) | 2015-12-06 | 0:46 | Description. **Full transcript** (auto). Points to the jk2.info articles (blocking, intersecting, force fights) |
| V6 | [Intersections example # 1](https://www.youtube.com/watch?v=HYdPLhwmRwA) | 2015-12-06 | 1:00 | Description (reference to jk2.info t=203, not readable). 6 sampled frames: raw saber-clash footage with no captions seen |
| V7 | [Intersections example # 2](https://www.youtube.com/watch?v=cJb6zbJbvnU) | 2015-12-06 | 0:09 | Description only. A pre-roll ad blocked the frame sample. **Footage not seen** |
| V8 | [Intersections example # 3](https://www.youtube.com/watch?v=wkaKMucA77A) | 2015-12-06 | 0:25 | Description. 2 sampled frames: caption "INTERSECTIONS STARTING FROM UPPER RIGHT (WD)" |
| V9 | [FF example - Gaining free pulls](https://www.youtube.com/watch?v=FsK3cEJThCw) | 2015-12-06 | 0:46 | Description (reference to jk2.info t=246, **read**, S8). About 18 sampled frames with captions: "Gaining pulls, example 1-5" |
| V10 | [A force fight in extreme descriptive detail](https://www.youtube.com/watch?v=rLeKhf4D_Zc) | 2016-03-02 | 1:09 | Description. No captions track, but the video is narrated **entirely in burned-in text**. Frames were read every 1.5 s from 0:03 to 1:08, so nearly all captions were captured |

Totals: **10 videos**.
- Full transcripts: **4** (V1, V3, V4, V5).
- Burned-in text read from frames: **4** (V2, V8, V9, V10).
- Description only: **2** (V6, V7). For V6, six frames were seen but they have no text.
- Descriptions: all 10 read.

---

## 3. Main technique table

Classification codes used in the **Original JK2 mechanic** column:
- **ENG**: original 1.02 engine mechanic
- **PT**: player technique built on mechanics
- **TAC**: tactical decision
- **AMC**: animation-movement combination
- **EXP**: exploit or version-specific (1.02 only, removed or changed in 1.03/1.04)

| Video | Date | Technique | Observed behaviour | Original JK2 mechanic | Bot implementation |
|---|---|---|---|---|---|
| V1 | 2015-02-15 | 7 swing directions x 3 stances | Transcript 1:28-1:45: "seven directions to swing your saber, multiplied by three different stances". Each swing has its own timing and coverage | ENG. Direction comes from the movement keys held when attack starts (S6 lists forward/back, upper left, left, lower left, lower right, right, upper right) | Pick direction by holding the matching move keys (e.g. W+D = upper right, see V8) on the frame `+attack` starts. Keep a per-stance, per-direction table of timing and reach |
| V1 | 2015-02-15 | Sabers collide in the air, unlimited ripostes | 1:45-1:53: "Sabers can collide in air, you can riposte an indefinite amount of times" | ENG (1.02 saber-vs-saber collision during attacks) | Model blade-vs-blade intersection. After a bounce, keep `+attack` held and choose a new direction (see riposte) |
| V1 | 2015-02-15 | Idle block by facing the point | 2:00: "When you're not attacking you will need to face the point of the opponent's sword to block the attack" | ENG (1.02 auto-block depends on facing and saber position) | When not attacking, keep yaw on the attacker's blade and the saber between the bodies. Avoid exposing flanks |
| V3 | 2015-03-14 | Full swing (blue/yellow) | 0:37-0:51: choose a direction and attack. A full swing starts after the previous animation has fully finished. Directions differ in timing | ENG | Release attack, wait until the saber is back to idle (`saberMove == LS_READY` **(inferred)**), then press direction + attack |
| V3 | 2015-03-14 | Chain swing (blue/yellow) | 1:00-1:12: swings that follow at once if attack is **held continuously** and a new direction is chosen. Opposite directions chain faster: L/R, UL/LR, UR/LL | ENG (chain transitions in the saber move table) | Hold `+attack`. During the current swing, switch the move keys to the opposite direction for the fastest chain, or a non-opposite one for slower timing variation |
| V3 | 2015-03-14 | Yellow chain limit | 1:36: yellow chains "sometimes stop at three, sometimes four and you can never chain more than five swings in a row" | ENG (medium-style chain counter) | Bot must expect a forced stop after 3 to 5 yellow chains. Plan the next action (distance or block) for that moment |
| V3 | 2015-03-14 | Late chain | 1:47-2:11: attack is not held continuously, but the swing is pressed again **before the animation returns to idle**. Faster than a full swing and surprises opponents who think you stopped. Can loop back into normal chains within the limit | ENG timing window (return/transition phase) **(inferred)** | Release attack after a swing, then re-press attack + new direction during the return animation. Randomise the delay to vary rhythm |
| V3 | 2015-03-14 | Blue chains are unlimited and faster | 2:19: "The blue style works the same way, only that there is no chain limit and it is much faster" | ENG | In blue, chain indefinitely while holding attack. Range is short, so stay closer |
| V3 | 2015-03-14 | Avoid "ballerina" spins | 2:53: some combinations make you twirl around, which the author avoids. Wiki: spinning opens you to counters | AMC (certain direction pairs produce spin transitions) | Blacklist direction pairs that produce spin transitions, except as a deliberate timing change while closing in |
| V4 | 2015-05-17 | Red right swing as opener | 0:11-0:20: the right swing is often used as an opener, has long range, does 100 damage per hit, and its range keeps opponents away | ENG (red damage and reach) plus TAC | Open from max red reach with right + attack. Turn the view toward the target during the swing to add reach |
| V4 | 2015-05-17 | Aim during the swing (reach) | 0:11: "Every swing can be optimized by moving the mouse to reach the opponent". Wiki: point the tip at the enemy throughout the swing, mostly for yellow and red | ENG (blade trace follows view angles during the swing) | During a swing, steer yaw/pitch so the blade tip tracks the target's centre |
| V4 | 2015-05-17 | Red recovery risk | 0:30: slow recovery, so you must stay alive if you miss, they block, or they survive | ENG (long red recovery) plus TAC | After a red swing, if it did not kill: retreat, block-face, or jump. Do not stand in range |
| V4 | 2015-05-17 | Red combo through an imperfect block | 0:37-0:57: keep holding attack and pick a new direction. Requires the opponent to block **imperfectly** (your blade hits outside their saber collision box), so "aiming at their feet is usually the way to go" | ENG / EXP (1.02 red riposte on imperfect block; later patches changed blocking, see S10) | Hold `+attack`. On the blocked or bounced event, choose a new direction and aim low (feet, low swings). Only valid when the block contact is outside the defender's box |
| V4 | 2015-05-17 | Non-neighbour directions for easier red combos | 1:23: choosing directions that don't neighbour the last one gives slower combo swings that are easier to aim | ENG (transition durations) | When chaining red after a block, prefer a direction that is not adjacent on the 7-direction ring |
| V4 desc. | 2015-05-17 | Blue/yellow combo needs no aim outside the box | Description: blue and yellow "does not require you to aim outside of their saber collision box", so you can combo "until you hit, miss or... die" | ENG | Blue/yellow: keep holding attack after blocks and chain freely |
| V2 | 2015-02-27 | Coverage | ~0:27 label "COVERAGE" (style part of label hidden) | PT (wiki: a swing that "closes a line" during and after the attack) | Pick swing directions that leave the blade between you and the opponent's likely afterblow |
| V2 | 2015-02-27 | Yellow reach swing | ~0:30-0:37 label "YELLOW STYLE / REACH SWING" | PT (ENG aim during swing) | Yellow swing started at the edge of range while turning the tip onto the target |
| V2 | 2015-02-27 | Red BS (backslash) | ~0:35-0:37 label "RED STYLE / BS" | ENG special move | When the enemy is close **behind**: back + attack (S6). Red does 120 per hit |
| V2 | 2015-02-27 | Yellow double hit (vs red) | ~1:00 label "YELLOW STYLE / DOUBLE HIT" | ENG (multi-hit while the blade stays in the body) plus PT | Swing, then turn the view **against** the swing direction so the blade stays in the body (S6, S8 "wave pattern"). 2 x 60 = 120 dmg yellow (S8) |
| V2 | 2015-02-27 | Idle block vs yellow | ~1:02 label "IDLE BLOCK" next to "YELLOW STYLE" | ENG | See V1 idle block |
| V2 | 2015-02-27 | Red instant counter | ~1:10 label "RED STYLE / INSTANT COUNTER" | ENG plus PT (wiki "Counter": "clicking attack just as you block an opponent's attack") | On a block event, press attack (+ direction) at once to riposte |
| V2 | 2015-02-27 | Yellow riposte | ~1:17 label "YELLOW STYLE / RIPOSTE" | ENG | After your blade is blocked, keep holding attack and choose the new direction |
| V2 | 2015-02-27 | Yellow intersection block | ~1:20 and ~1:40 labels "YELLOW STYLE / INTERSECTION BLOCK". Later frames show a yellow player fighting several opponents | ENG plus PT (block an incoming swing with your own swing crossing it mid-air, then riposte in a chosen direction, S6) | Predict the enemy swing path and start a counter-swing whose path crosses it. On collision, hold attack and pick the riposte direction |
| V8 | 2015-12-06 | Intersections starting from upper right (WD) | Frame caption "INTERSECTIONS STARTING FROM UPPER RIGHT (WD)". This confirms the upper-right swing is W+D + attack | ENG input mapping plus PT | Upper right = forward + strafe right + attack. Use as the opening of an intersection exchange |
| V6, V7 | 2015-12-06 | Intersections examples 1-2 | V6 frames show only saber clashes. V7 not seen. The explanation was in jk2.info t=203 (unavailable) | ENG plus PT | See V2 intersection block. Detailed counter-pairs are **unknown** |
| V9 | 2015-12-06 | Gaining free pulls: swing or jump while being pushed | Captions: example 1 "GETS PUSHED WHILE JUMPING" then "GAINS FREE PULL AND KICK BECAUSE OF THAT". Examples 2-4 "SWINGS WHILE BEING PUSHED" then "GAINS FREE PULL AND KICK BECAUSE OF THAT". S8: the one who gets pushed **but not stunned** gains the advantage. Swinging (blue/yellow quick swings) or jumping makes you slide instead of fall | ENG (1.02 push/pull knockdown rules, S8) | When the enemy charges push/pull, be mid quick swing or airborne. After the slide, immediately pull, then kick |
| V9 | 2015-12-06 | Counter to the above: pull after the swing | Example 5 captions: "GETS PULLED AFTER THE SWING", "AND KICKED AT THE RIGHT TIME". S8: an experienced player counters by pulling **after** the swing ends | ENG plus TAC | Do not pull while the target is swinging or jumping. Pull just after its swing ends, then kick |
| V10 | 2016-03-02 | Pull an airborne/vulnerable opponent | 0:06: "See him jumping with weird slash / Pull him towards me to hit him while vulnerable" | ENG plus TAC | If the enemy is airborne in an attack anim, use pull to drag it into your swing |
| V10 | 2016-03-02 | Grip-stun to set up pull-kick, counter-grip | 0:08: "He grips me to stun me and to pullkick / I counter grip him out of the way" | ENG (grip stun) plus TAC | Defensive answer to a grip: grip back or push/pull the gripper away. Offensively, grip briefly, then pull and kick |
| V10 | 2016-03-02 | Push for aerial opportunity; pull up as he moves | 0:09 "I try to push him for aerial opportunity. Miss". 0:10.5 "Seeking out aerial again, by pulling him up when he makes a move" | ENG (push/pull on airborne or moving target launches) **(launch behaviour inferred)** | Use push or pull when the target starts a move, aiming to launch it into a helpless airborne state, then follow up |
| V10 | 2016-03-02 | Pull-down, finish before rage | 0:12 "I find the pull-down, and try to take him out completely before he uses rage, but too late" | ENG (moving target close to puller falls, S8) plus TAC | When the target moves within knockdown range, pull to floor it, then burst damage before it activates rage/protect |
| V10 | 2016-03-02 | Use rage to deny the counter | 0:13.5 "Now I gotta use rage to prevent his counter attack" | ENG plus TAC | When you are floored with a counter threat, activate rage (dark) or protect (light) |
| V10 | 2016-03-02 | Insta-counter; stay out of range | 0:16.5 "I attempt an insta-counter". 0:18 "I move to stay out of immediate range" | PT plus TAC | Attack on block. Otherwise hold a distance just outside enemy reach |
| V10 | 2016-03-02 | Rage management | 0:19.5 "I turn off rage before him to start gaining force again" | ENG (force regen paused while a power is active **(inferred)**) plus TAC | Deactivate rage as soon as the threat window ends, so regen starts before the opponent's |
| V10 | 2016-03-02 | Pull-kick | 0:21 "I get the chance to pullkick, he falls". 0:22.5 "I use the rest of my force and manage another pullkick". 0:24 "I miss the kick" | ENG (pull stun, then kick; S8: a kick on a standing player has a 20% fall chance) | Pull at close range, then jump into or off the target to kick **(kick input inferred)**. Spend remaining force on repeats |
| V10 | 2016-03-02 | Out-of-rage window: rush | 0:25.5 "He's out of rage, low on HP and force". 0:30 "Rushing him to prevent him getting too much HP and force regen, attempting a fatal direct hit, it gets blocked" | TAC | Track the enemy's rage cooldown, HP and force. When all are low, press the attack immediately |
| V10 | 2016-03-02 | Missed DBS; jump out of pull-kick range | 0:27 "He misses a DBS, jumps to get out of pullkick range" | ENG plus TAC | After a missed special, jump or back off out of pull+kick range |
| V10 | 2016-03-02 | Pull into the air then push away (to heal) | 0:31.5 "He pulls me out of the way, into the air, pushes me away probably to get more HP" | TAC | Use pull then push to create distance before healing or draining |
| V10 | 2016-03-02 | Feint + blue uppercut to land close | 0:33 "I feint and uppercut to land close to him" | AMC (blue crouch+forward+attack lunge/"uppercut" breaks the fall and redirects in air, S6/S8) | In the air, crouch + forward + attack (blue) to cut the fall and land next to the target |
| V10 | 2016-03-02 | DBS attempt and counter DBS | 0:34.5 "I pull off a DBS but miss, though almost hit him when he pulls". 0:36 "He does a counter DBS" | ENG special | DBS = crouch + back + attack with the enemy close behind, usually done in the air (ADBS) |
| V10 | 2016-03-02 | Chip slash | 0:37.5 "I miss the chip slash" | PT (term not defined in any source) | Unknown. Probably a small quick hit **(uncertain)** |
| V10 | 2016-03-02 | Guard your pull-kick with a slash | 0:39 "He pushes me, I whiff the opportunity to counter pull-kick, guarding his pullkick with a slash instead" | TAC | When the enemy goes for a pull-kick, swing to make yourself slide (see V9) instead of falling |
| V10 | 2016-03-02 | Backflip to reverse momentum | 0:40.5 "I backflip to him to reverse the momentum, hoping to find an unexpected pullkick" | AMC (back flip off a surface **(input inferred)**) | Flip toward the enemy to change approach timing, then pull-kick |
| V10 | 2016-03-02 | Holding forward when pulled = fall | 0:42 "He counter-pulls, I fall because I still held forward" | ENG (S8: pressing any movement key while close to a puller or pusher means you fall) | **Release all move keys** when an enemy push/pull is imminent and you are close |
| V10 | 2016-03-02 | Early backslash on a raged player | 0:43.5 "I am forced into rage (no pun), he does an early backslash, I miss the opportunity to counter attack" | TAC (S8: don't BS/DFA too early while the target still has rage/protect) | Do not commit backslash or DFA while the target has rage or protect available |
| V10 | 2016-03-02 | Heal at a distance | 0:45 "We both go for some HP, he doesn't risk further contact yet" | TAC (heal or drain at range) | Disengage to heal when HP is low and force allows |
| V10 | 2016-03-02 | Missed pull-down / launch | 0:48 "Miss the opportunity to pull him down, miss the pull to launch him up" | ENG | Same as pull-down and launch above. Timing-critical |
| V10 | 2016-03-02 | Head-kick; kick = dead | 0:49.5 "I get headkicked, and fall. Kick = dead now". 0:51 "He tries to finish me with a red slash instead, just slightly late" | ENG (fallen players do not block, S8) | When the enemy is floored with no rage or protect, finish with the fastest sure hit (kick or red slash) |
| V10 | 2016-03-02 | Make distance after healing; feint away | 0:52.5 "I get my HP, making distance". 0:54 "I feint away to avoid a follow-up" | TAC | After heal, retreat or feint before re-engaging |
| V10 | 2016-03-02 | Throw upward for a head-kick; pull-down on a wall | 0:55.5 "He throws me upwards, hoping to headkick me probably". 0:57 "...catches me straight after with a pulldown as I try to escape on the wall" | ENG plus TAC | Launch the target upward with push or pull, then kick at landing. Pull a wall-running target down |
| V10 | 2016-03-02 | Missed DBS punished by head-kick | 0:60 "I gotta use rage. He misses a DBS, I find a headkick, but miss a backslash". 0:61.5 "I miss, I try to bounce off directly with a DBS, but fail" | PT | After the enemy whiffs a special, kick, then backslash. A "bounce off" DBS chains off the kick **(uncertain)** |
| V10 | 2016-03-02 | Free pull-kick when out of rage; yellow finisher | 0:64.5 "He gets a free pullkick, and I'm out of rage". 0:66 "He finishes me with a yellow slash" | TAC | Same as above. Finish with yellow when the target is floored and resourceless |
| S6 wiki | 2015 | DFA (red) | "Red style's forward leaping attack. It is done by attacking, and pressing jump while moving forward after the saber goes past the line of your body. Deals 175 damage, but easy to counter" | ENG special (`LS_A_JUMP_T__B_` **(inferred)**) | Red only. Hold forward, press attack, then press jump once the blade has passed the body line. Use only when the target cannot counter (floored, stuck, out of rage, S8) |
| S6 wiki | 2015 | Yellow "DFA" (flip attack) | "A jumping move where you swing downwards while upside down in air. Done by pressing jump in front of an opponent and forward + attack shortly after. Deals 65 damage... easily countered" | ENG special (`LS_A_FLIP_STAB`/`LS_A_FLIP_SLASH` **(inferred)**) | Yellow. Jump at close front range, then forward + attack shortly after. Low priority |
| S6 wiki | 2015 | BS backslash | "Pressing back + attack when an opponent is close behind the player. It is usually not blocked". Red 120, yellow 105, blue 80 per hit | ENG special (`LS_A_BACK` **(inferred)**) | Target directly behind and close: back + attack. Standing |
| S6 wiki | 2015 | DBS (double-handed backslash) / ADBS | "Like BS, but done crouching. Most times executed in air called ADBS." Red 145, yellow 105 per hit. "Blue style uses a simple backstab" | ENG special (`LS_A_BACK_CR`, blue `LS_A_BACKSTAB` **(inferred)**) | Target close behind: crouch + back + attack. Airborne variant: in the air, crouch + back + attack |
| S6 wiki | 2015 | Uppercut (blue) | "An upwards stab in blue stance. Done by crouching and pressing forward + attack at any time. Gives multiple hits, each dealing 40 damage. It can be used to expand the time in air as it breaks the fall" | ENG special (blue lunge `LS_A_LUNGE` **(inferred)**) | Blue: crouch + forward + attack. In the air it is used as a fall-breaker and direction change (S8) |
| S6 wiki | 2015 | Counter | "Clicking attack just as you block an opponent's attack" | ENG plus PT | On a parry event, issue `+attack` within a few frames |
| S6 wiki | 2015 | Riposte direction rule | Keep holding attack after being blocked and choose a new direction. If the same direction stays pressed, "a random direction will be chosen, however it can never be the same direction twice in a row" | ENG | Always set an explicit new direction on the bounce frame. Never rely on the random pick |
| S6 wiki | 2015 | Red riposte chain on the strong of the blade | Red ripostes chain indefinitely "granted that they are aimed towards the strong of the blade". Strong = lower half of the blade, weak = upper half. Pointing your tip at the enemy (weak) denies red ripostes | ENG (contact point on the blade affects the outcome **(mechanism inferred)**) | Attack: aim red ripostes at the lower half of the enemy blade or low on the body. Defence: lay the blade more horizontally, looking slightly down, with the tip toward the enemy |
| S6 wiki | 2015 | Transition riposte (stance switch) | Start a yellow swing, switch to red before the opponent blocks. The riposte then comes out in red. Works with all three stances | ENG / EXP (stance change takes effect on riposte) | Press `saberAttackCycle` during the swing, before contact, to riposte in another stance |
| S6 wiki | 2015 | Multiple hits | Keep the saber in the opponent as long as possible by turning the view against the swing direction. Double hits common, triples rare or against a wall | ENG (damage applied per trace frame while in contact **(inferred)**) | Counter-rotate yaw against the swing during contact. Pinning against a wall raises hit count |
| S6 wiki | 2015 | Lead with the blade | "When you're close to being in range, it is more wise to swing first and then move your legs" | TAC | At edge of range, start the swing first, then close in |
| S8 forum | 2015 | Push/pull knockdown rules | Moving (any movement key) means you fall if the opponent is close. A kick on a standing player has a 20% fall chance. Push stuns longer than pull but also has longer self-recovery. Pulling, pushing, jumping, using drain or grip, or swinging can all be pushed or pulled from anywhere: you slide, don't fall, and are open to kicks. Fallen players' sabers don't block | ENG | See section 4.4. Encode these as state checks for both offence and defence |
| S8 forum | 2015 | Red forward slash on fallen players | "Timing and aiming it correctly can often gain you 3-4 hits in one go (300-400 damage before rage/protect)", and it knocks them away | PT | On a floored target, forward + attack in red, aimed through the body |
| S8 forum | 2015 | Don't roll near opponents | Pull/push slows a roll so you can be kicked or BS'd. Roll-pulls are fine if you end up not too close to their feet | TAC | Avoid rolls within kick range. A roll followed by a pull is allowed at range |

---

## 4. Technique notes by category, with exact inputs

Input notation: W/A/S/D = forward/left/back/right, C = crouch, Space = jump, Attack = `+attack`, Cycle = `saberAttackCycle` (stance switch, default middle mouse per S6). Inputs from S1-S9 are quoted or paraphrased from the source. Inputs marked **(inferred)** come from knowledge of the original 1.02 code and are not stated by the channel.

### 4.1 Movement

- **Distance keeping.** Source: V10 0:18 "move to stay out of immediate range", V10 0:52-0:54, V4 0:20, S6.
  - Hold the distance just outside the enemy's current-stance reach.
  - Use the red right swing's reach to keep opponents away (V4).
  - Close in only by leading with the blade (S6).
- **Movement keys during enemy push/pull.** Source: S8, V10 0:42.
  - Standing still with no move keys pressed protects you from being floored by a close pull or push.
  - Holding any movement key when close means you fall.
- **Jumping or swinging when pushed.** Source: S8, V9.
  - Being airborne or mid-swing makes you slide instead of fall.
  - This can be used on purpose to "gain free pulls".
- **Air control with the blue uppercut.** Source: S6, S8, V10 0:33.
  - Blue, crouch + forward + attack: breaks the fall and extends air time.
  - Used to change direction and to feint in the air, and to land next to the opponent.
- **Backflip toward the enemy.** Source: V10 0:40.5. Used to change approach timing. The exact input is not stated. In 1.02, a back flip is jump while moving back with an obstacle or wall behind **(inferred, uncertain)**.
- **Escape onto a wall.** Source: V10 0:57. Attempted, then countered with a pull-down. No input stated.
- **Rolls.** Source: S8.
  - Avoid rolls near opponents.
  - A roll followed by a pull ("roll-pull") is fine if you end up not too close.
  - Roll input in 1.02: crouch while moving sideways or forward on the ground **(inferred)**.
- **Not covered by any source:** strafe jumping, circle strafing, directional jump specifics, force jump heights, rotational DFA.

### 4.2 Saber attacks

- **Directions.** Source: S6, V1, V8. There are 7 directions; the movement keys held when attack starts choose them:

  | Direction | Keys |
  |---|---|
  | Forward/back (overhead) | W, or S **(inferred)** |
  | Upper left | W+A **(inferred)** |
  | Left | A |
  | Lower left | S+A **(inferred)** |
  | Lower right | S+D **(inferred)** |
  | Right | D |
  | Upper right | **W+D** (stated in V8) |

  No keys gives the default or forward swing **(inferred)**.
- **Stances.** Source: S6.
  - Blue: fast, low damage, short reach.
  - Yellow: medium, good reach and damage.
  - Red: strong, slow.
  - Switch with Cycle.
- **Full swing.** Source: V3 0:45. Direction + Attack after the previous animation has finished.
- **Chain swing.** Source: V3 1:00-1:36.
  - Hold Attack and change the direction keys during the swing.
  - Opposite pairs chain fastest: L/R, UL/LR, UR/LL.
  - Yellow chains are limited to 3-5, never more than 5. Blue chains are unlimited.
  - Red does not chain without contact. Red chains only through ripostes (S6, V4).
- **Late chain.** Source: V3 1:47-2:11. Release Attack, then press Attack + direction again during the return animation, before idle.
- **Riposte / combo.** Source: V4, S6.
  - After your swing is blocked, keep Attack held and choose a new direction.
  - Red requires an "imperfect block": contact outside the defender's saber collision box. Aim at the feet.
  - Non-neighbour directions give slower, easier-to-aim red combo swings.
  - With the same direction held, the game picks a random different direction.
- **Transition riposte.** Source: S6. Press Cycle during a swing, before the block lands. The riposte comes out in the new stance; yellow then red is the cited example.
- **Reach swing and aiming.** Source: V4, S6, V2. Track the target with the view so the tip points at it through the swing.
- **Multiple / double hit.** Source: S6, S8, V2 1:00. Turn the view opposite to the swing direction while the blade is in the body. S8 calls it a "quite simple wave pattern" of character and mouse movement. Yellow double hit = 120 damage.
- **Specials** (damage values from S6):

  | Special | Input | Damage |
  |---|---|---|
  | BS (backslash) | S + Attack, enemy close behind | 120 red / 105 yellow / 80 blue per hit |
  | DBS (crouched backslash) | C + S + Attack, enemy close behind. In the air it is the "ADBS" | 145 red / 105 yellow per hit. Blue does a backstab instead |
  | Red DFA | W held, Attack, then Space once the blade passes the body line | 175. "Easy to counter" |
  | Yellow flip attack ("yellow DFA") | Space in front of the opponent, then W + Attack shortly after | 65 |
  | Blue uppercut | C + W + Attack, any time | 40 per hit, multiple hits |
- **Red forward slash on fallen players.** Source: S8. Can give 3-4 hits (300-400 damage) and knocks the target away.
- **Saber throw.** Source: S8. Mentioned only as frowned upon in force fights: "absurd amount of damage", hard to counter. Input not stated. In 1.02 it is secondary attack (`+altattack`) **(inferred)**.
- **"Chip slash".** Source: V10 0:37.5. Undefined term **(uncertain)**.
- **Not found in any source:** "RDFA" (rotational DFA). Lunges other than the blue uppercut are not named either. In the original code the blue crouch-forward move is the lunge, so the "uppercut" may be what other players call the lunge **(inferred)**.

### 4.3 Defence

- **Idle block.** Source: S6 *Basic defence*, V1 2:00.
  - When not attacking, a frontal zone blocks attacks at any height. This works while running, walking, jumping, crouching and rolling.
  - Side attacks hit unless you turn to face them.
  - Keep the saber between you and the opponent. Look slightly down so the blade lies more horizontally and the point aims at the opponent. This covers more blade and denies red ripostes.
- **Intersection block.** Source: S6, V2, V6-V8. Block by attacking: your swing crosses the enemy swing in mid-air. The collision gives "a riposte in a direction of your choosing". The specific effective counter-pairs were in jk2.info t=203 (not available). Only "starting from upper right (WD)" is confirmed (V8).
- **Coverage.** Source: S6, V2 0:27. Pick swings that close a line during and after the attack, so the opponent's afterblow hits your blade.
- **Counter / insta-counter.** Source: S6, V2 1:10, V10 0:16.5. Press Attack as you block.
- **Punishing recovery.** Source: V4 0:30, S8, V10.
  - Red recovery is slow.
  - A missed DBS or BS leaves you open; the opponent then jumps away (V10 0:27) or head-kicks (V10 0:60).
  - Early BS/DFA against a target that still has rage/protect gives them a free counter (S8, V10 0:43.5).
- **Fallen players do not block.** Source: S8. Getting floored is the main danger in force fights.
- **Not available:** the jk2.info "blocking system in 1.02" articles (t=129, t=606), which explain the full parry logic. Section 5 lists what is missing.

### 4.4 Force (from S8 and V9/V10; force-fight "FF" or push-pull "PP" duel format)

- **Pull/push knockdown rules.** Source: S8.
  - Moving + close to the opponent means you fall.
  - Pulling, pushing, jumping, using drain or grip, or swinging makes you pullable or pushable from any range. You slide (no fall) and are open to kicks.
  - Push stuns longer but takes the pusher longer to recover.
  - Both can be used just to stun and approach.
- **Kick.** Source: S8, V10.
  - You must be close. You risk being pulled or kicked yourself.
  - A kick on a standing player floors them 20% of the time.
  - Pull-kick is the core combo.
  - A head-kick on a launched or airborne target floors it (V10 0:49.5, 0:55.5).
  - Kick input not stated. In 1.02 it is jumping into or off the opponent **(inferred, uncertain)**.
- **Gaining free pulls.** Source: V9, S8. When you expect a push, be mid quick swing or jumping. You slide, keep your footing, then pull + kick. Counter: pull just after the enemy swing ends.
- **Grip.** Source: V10 0:08, S8.
  - Grip stuns for a pull-kick setup. Counter-grip to break it.
  - Etiquette: no wall-grip, no grip on a raged player, no "quick tap" or "carousel" grips.
- **Rage (dark) / protect (light).** Source: S8, V10.
  - Activate when floored to survive.
  - Rage has a long cooldown. Darksiders must stay standing about 10 s after rage, or the next fall kills (S8).
  - Turn rage off early to resume regen (V10 0:19.5).
  - Protect has no real cooldown and is "a lot more powerful than rage" (S8).
- **Drain / heal.** Source: S8, V10.
  - Both are used at a distance to regain HP (V10 0:45, 0:52.5).
  - Etiquette: after draining, wait until the victim would have regained the force before attacking.
  - When drained, don't spend force; "hold them hostage" with the saber.
- **Absorb, lightning, saber throw.** Source: S8. Discussed only as community restrictions: absorb is frowned upon except against grips, lightning 3 is "rude", saber throw is overpowered. No tactical inputs.
- **Speed, see, mind trick.** No coverage.
- **Server context.** Source: S7 sample config, S8 discussion.
  - Force-regen settings change the meta drastically. Force-fight play assumes fast regen.
  - 1.02 saber servers ran `sv_fps 100`.

---

## 5. Open questions

1. **Blocking rules in 1.02.** The two jk2.info blocking articles were not retrievable. A bot needs the exact conditions for these outcomes:
   - perfect vs imperfect block
   - "saber collision box"
   - strong vs weak of the blade
   - bounce vs knockaway

   The best source now is the ported `bg_saber.c` / `w_saber.c` (blocking, bounce and saber-lock logic, e.g. `WP_SaberCanBlock` and the `saberBlocked` values). These function names come from memory of the original code and were not checked against the fork in this research.
2. **Intersection counter-pairs.** Which incoming direction is intersected by which counter swing was only in t=203 and is unknown. V6-V8 footage could be analysed frame by frame by a person.
3. **Riposte timing per direction.** The sources say each direction has its own riposte timing ("learn the timing of each of the ripostes"), but give no numbers. Derive them from the animation table (`saberMoveData` durations and transitions) in the fork.
4. **Yellow chain-limit rule.** The limit is "3, sometimes 4, never more than 5" (V3). Which sequences stop at 3 vs 4 is not stated. Check the medium-style chain counter in code.
5. **Kick, back flip, roll and wall-escape inputs** are not stated by the channel. The inferred inputs need verification in the ported `PM_CheckJump`/flip-kick code.
6. **"Chip slash"** and **"bounce off with a DBS"** (V10) are undefined terms.
7. **RDFA, strafe jumping, circle strafing, force speed** do not appear in any reachable channel material. If needed, other sources are required.
8. **Exact red DFA window.** "After the saber goes past the line of your body" needs a frame window from the code (`PM_SaberJumpAttackMove` conditions).
9. **Is DBS possible standing as well as in the air for all stances?** The wiki says yellow DBS exists (105) and blue uses a backstab. This should be confirmed against the special-move selection in the fork.
10. **JKHub "promotion for new players" thread** (S10). It is reportedly by the same author and lists JKA vs 1.02 differences: blocking, red combos, knockback, damage, and a red double hit of 100+100. It could not be read, so its claims are only known from a search-engine summary.
11. **Missed labels.** V2 labels were sampled every 2.5 s. Labels shown for less than about 2 s may have been missed, and some labels were covered by the player overlay.
