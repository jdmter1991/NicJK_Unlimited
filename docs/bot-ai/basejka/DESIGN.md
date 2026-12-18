# The shared BaseJKA / jka_jk2_1.02 saber layer (Bot_JKAX)

The layer is `bot_features` 134217728 (on by default; the default is now 247458303). It runs in
`BotInputToUserCommand_Head` after the general logic, only when `g_jk2_102sabersystem` is 0.

**One AI for both configurations.** BaseJKA and jka_jk2_1.02 use the same function. Where they differ, it reads the
live settings (`BotJAX_CanBlockStance`: `japp_saberTweaks`, `ST_REDUCE_SABERBLOCK`; `JK2O_TWEAKSABER & ST_JK2RDFA` for the
DFA order; `g_lightningBlockEnabled`) and the actual player state (saber move, weapon time, chain count, torso timer).

**JK2 1.02 is excluded.** The hook is gated on `!g_jk2_102sabersystem`. Bot_JK2X and every *_jk2.c file are unchanged,
and the build checks that Bot_JK2X is byte-identical.

**Structure.** The layer follows the JK2 1.02 layer's tested structure (its own copy, own state `jax[]`, own counters
`botJAXEval`), with JKA's rules. Each frame:

1. **Saber lock:** tap attack every other frame (JKA counts new presses, one a server frame). Record who comes out of it
   down or staggered.
2. **Read the fight:**
   - our measured wind-up time;
   - his swing, 0.45 s ahead along it;
   - whether he is open (return, bounce, stagger, knocked down, turned away, wind-up slower than ours);
   - whether he is "at work" (a swing or chain under way);
   - whether his stance can be blocked at all with ours (`BotJAX_CanBlockStance`).
3. **Gates:**
   - no Force from other layers inside saber reach (a hand held out cannot block);
   - no jumps from other layers inside saber reach.
4. **Evade** what cannot be blocked: back attacks, DFAs, specials, a stance ours cannot stop. Jump back from a DFA.
5. **Riposte** when our swing is blocked. The riposte is prepared during a swing into his guard: attack held plus the
   direction away from his blade. During JKA's visible bounce, the follow-up chains on.
6. **Insta-counter:** after our parry, attack is held until the counter swing starts. Against a riposter, the first parry
   stays a block.
7. **Back attacks** when he is right behind (medium / strong: the crouched backslash; blue: the backstab).
8. **JKA specials with their own inputs:**
   - lunge for blue, dual and staff: crouch, then forward + attack;
   - yellow flip and red DFA: jump, then forward + attack while rising (red under ST_JK2RDFA: attack, then jump);
   - the rotating DFA: turn with the target through the leap;
   - the kick: jump + forward body to body, also after a pull.
9. **Own swing:**
   - close the distance in the wind-up;
   - the double hit (turn against the swing once the blade is in him);
   - chain only while the stance's chain lasts (`BotJAX_ChainLeft`, from `PM_SaberKataDone`) and he is open, else back to
     ready;
   - intersect his swing with ours when it comes during our swing.
10. **Openings:** strike at once into his return, bounce, stagger, fall, or a slower wind-up.
11. **Low health:** retreat facing him; drain from outside reach, heal at 200+; run for a visible health pickup.
12. **Force at the right moments:**
    - push at a jumper; pull after his swing (then strike or kick);
    - lightning only when his saber cannot take it; grip while his saber is busy;
    - saber throw at someone floored or turned away;
    - absorb against his Force; protect when hurt; heal and drain at range; speed to chase.
13. **In reach:**
    - against red with a lighter stance, keep at red's reach and strike in its recovery;
    - hold the guard while he is at work;
    - kick a turtle;
    - probe from inside reach, with the chance set by skill, stance matchup (`BotJAX_StyleBias`: dual counter-punches,
      staff presses, against red wait) and the bot's personality (`BotJAX_Personality`: balanced, aggressive, defensive,
      counter-puncher, mobile - fixed per bot by its name);
    - circle at walking pace and edge in, turning back at walls;
    - with a coming swing and our saber still busy, hop back out of it.
14. **Opponent model**, per enemy: does he riposte, block, punish our returns, attack a lot? This changes counters, probe
    chances, directions and the DBS rate.

**Stance choice** stays with the existing `Bot_SelectStyleTargeted` (bot_features 16): a matchup table plus what the
enemy does. The new layer does not change stances, apart from no extra cycling.

**Skill** (1-5) sets:
- the reaction chance per enemy swing (35 % + 12 % per level);
- which techniques are used (ripostes from 2, intersections, double hits, adaptation, Force tricks from 3, DBS turns
  from 4);
- the probe timing.

Higher skill decides better; it gives no damage bonus.

**Testing parts:** `bot_jkaTactics` switches parts off (bits as `J2XP_*`: 1 evade, 2 block, 4 swing, 8 double hit,
16 follow-up, 32 specials, 64 recover, 128 counter, 256 pursue, 512 Force, 1024 approach, 2048 in-reach play).
**Developer trace:** `developer 3` prints JAX / JAXF / JAXSW / JAXHIT lines.

**Cost:** one pass a bot think, no entity searches except a health-pickup scan every 0.5 s at low health. Fixed-size
state per bot, no allocation.
