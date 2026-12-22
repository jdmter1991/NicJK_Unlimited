# Campaign script activation and player doubles

## Taspir 2 ceiling collapse

OpenJK SP lets ICARUS activate the script owner by its target name or the literal “self”. NicJK rejected named self activation and searched for a target named “self”. In the original Taspir 2 replay, seven ceiling blocks received a use command but stayed active. The mover trace identified block_c as the source of 14 pushes against the scripted player in 325 ms.

The Release game module now allows these calls from SP scripts. Ordinary target chains retain their recursion guard, including those invoked by a use callback. Multiplayer retains its previous behavior. Freeing a moving campaign entity retires its active ROFF motion so it cannot affect a reused entity slot. The build had zero warnings and zero errors.

| Taspir 2 opening | Samples | Maximum displacement from OpenJK |
| --- | ---: | ---: |
| OpenJK SP | 429 | 0 |
| NicJK before | 429 | 45.453 units |
| NicJK vanilla | 430 | 0.020 units |
| NicJK MD | 430 | 0.020 units |

Both fixed runs stayed on the reference mark to the precision of the logs. Both reached BOTH_CIN_3 and camera release with no recorded mover pushes. These checks cover the player root, script events and animation assignment. They do not measure every joint or particle.

## Related checks

- T1_Sour triggered the baddyDoor movement callback at tick 96825, exactly when the script used “self”. The earlier missing falcon_obj.IBI warning remains.
- T2_Rogue issued four explode1 self activations without the rejection warning. Both engines reported a missing t3_rogue/field_off.IBI.
- T2_Wedge used the same six-trigger route in both engines. Each recorded seven starts and seven stops, including six fallingbomb1 self activations. SP ended the test route at 100 health. In NicJK an officer killed the player with flechette fire after the last camera. The earlier three-beacon run used a different trigger order.
- T2_Rogue, T2_Wedge and the T1_Sour door check used vanilla animations. The effect checks count script commands and rejected activations. Visual effects still need frame comparisons.

## Earlier spawn change

Before the script change, visible clients replayed Academy 5, Academy 1 and T1_Sour with male nicsithsidious_vanilla/default and saber_sidious_hd. Tests used Normal difficulty and 5× requested speed with 50 ms steps. The Academy 5 verifier passed with stock and MD animations, including facing and initial placement, 15 animation cues, 21 look cues, stationary Kyle and moving exits. The player's exit travel differed by about five units. Both Academy 1 versions transitioned to Yavin 2 without an explicit camera disable.

The second T1_Sour double ended its sampled walk 214–220 units from OpenJK after the introNav2b command. The first goal was within one unit before the second leg. The earlier capture also shows this divergence. The fifth double had many more logged samples in NicJK. Sample count alone cannot establish visibility. Compare navigation and visibility independently. This remains open.

A copied OpenJK probe initially read its original input directory. Those runs were excluded from trigger comparisons. The Taspir 2 opening comparison uses an uninterrupted SP opening before any trigger is needed. The corrected probe processed all six T2_Wedge goals. The updated runner verifies the input path embedded in the installed game module before launching a client. Its escort, impact, failure and speed tests passed.

The evidence package includes filtered traces, an executable Node check and CSV comparisons. Distances are in game units. Camera sample times use the first rendered lens tick to handle client clock resets between maps. The final sample is the last one recorded before camera disable or the end of the capture.
