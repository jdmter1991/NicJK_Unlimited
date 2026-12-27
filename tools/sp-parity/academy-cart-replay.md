# T1_Surprise cargo cart and ending

The route now reaches all three camera sequences and mission selection in OpenJK SP and both NicJK animation profiles. The 34-map stock ledger records 83 of 115 completed matching sequences. It keeps site 30 under review.

## What blocked R5

In both clients the droid's collision hull met a Force-operated cargo cart at X 1894. The route had bypassed that interaction. Model *71 has a local center near (0, -2, -9) and an authored origin of (1946, 5398, 414). The corrected planner translates its center to (1946, 5396, 405). The brush test checked all 34 Academy maps, covering 562 translated brushes across 26 maps and 3,318 with zero offset. Vjun1 trigger 128 was the single translated trigger.

The runner presses Use at R5 and aims Force Push at the cart. The game moves the cart, advances the droid's goals and spawns the last wave. The runner approaches enemies and attacks with ordinary inputs. These are accelerated trigger tests with travel shortcuts. Full campaign traversal remains unverified.

## Site 30 measurements

Both NicJK runs used male nicsithsidious_vanilla/default, saber_sidious_hd and japro-assets. Tests requested 5× speed, 50 ms steps and difficulty 1. Both comparisons use the same OpenJK trace.

| NicJK animation profile | Duration | Camera and dialogue timing drift | Views in bounds | Peak position delta |
|---|---:|---:|---:|---:|
| Stock | 18.60 s | 0 ms | 364/366 | 0.585 units |
| Configured MD | 18.60 s | 0 ms | 366/366 | 0.177 units |

The first stock view mismatch occurred 1,550 ms into the shot. Repeat captures are needed to distinguish sampling variation from a camera defect. OpenJK reported a missing scripts/tskn_cave_1.IBI during the route. Both engines reached mission selection. The MD comparison stays separate from the cumulative stock ledger.
