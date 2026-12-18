# Test matrix

All tests: the new local dedicated engine with the Steam data, `g_jk2_102sabersystem 1` unless stated, `sv_fps 20`,
`g_forcePowerDisable 0`, sabers only, `d_saberSPStyleDamage 1` (default), bots NicSithSidious Vanilla, Reborn, Kyle
Katarn, Dark Empire Luke, Palpatine Clone, Tavion (the user's choice for these tests) at skill 5, `bot_profileEval 1`.
Logs: `TaystJK_AI_Claude_Code_improvements_Builds\jk2_bot_tests\`.

| Test | Setting | What it checks | Run |
|---|---|---|---|
| Technique duel | mp/duel1, 2 bots, 4 min | every technique fires in a 1-on-1 | final_duel |
| Technique FFA | mp/ffa3, 12 bots, 4 min | techniques with several opponents, no errors, no teamkills | final_ffa12 |
| Specials trace | mp/ffa3, 6 bots, 3 min, `developer 3` | lunge, flip, DBS input sequences frame by frame | trace1-trace9 |
| Manual Block on | mp/duel1, `g_manualBlock 1` | the layer holds and releases the button | mb_on |
| Separation | mp/duel1, `g_jka_jk2_102sabersystem 1` | the layer does nothing under the jka_jk2_1.02 profile | sep_jkajk2 |
| A/B, both orders | mp/ffa3, 24 bots (12 + 12), 5 min | against today's bots (for information) | ab1-ab4, aa1 |
| Large population | mp/ffa3, 24 bots | errors, slow bot thinks | ab runs |
