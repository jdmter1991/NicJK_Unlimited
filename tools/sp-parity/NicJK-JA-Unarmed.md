# Jedi Academy • empty-handed starts and Rax’s retreat

23 December 2026

**86 of 115** camera sequences have matched through a recorded ending in both games across 34 maps. Of these, 17 met the current comparison limits at least once and 15 did so consistently. The [updated ledger](NicJK-JA-Camera-Progress.csv) includes unsuccessful attempts. The earlier total of 18 within limits at least once used the earlier camera sampler. Reprocessing the same Hoth III recording with the current sampler found two FOV differences above 0.2 degrees at site 35, peaking at 0.224 degrees.

## Unarmed starts

On Academy 1 and T2_Dpred the map starts the player with NOWEAPON. NicJK kept selectable fists in the inventory, so the player could switch back to melee right after ICARUS cleared the equipped weapon. The campaign now starts with WP_NONE, preserves an empty checkpoint, and prevents the multiplayer pistol fallback from equipping the player. Both prediction and the server keep unarmed movement separate from scripted torso holds and allow the player to switch to a newly acquired weapon.

* Four [early skips](NicJK-Empty-Skips.csv) matched OpenJK SP on camera commands, voice order, animation assignments and selected weapon. All 11 sampled frames after the T2_Dpred skip showed WP_NONE across 3.5 seconds of game time. T1_Rail, T1_Sour and Taspir II retained their sabers.
* In the [full openings](NicJK-Empty-Entry.csv), both engines transitioned from Academy 1 to Yavin 2 unarmed. The student and master animation assignments in that scene still differ. The T2_Dpred intro had 51 camera commands, seven voice lines and 12 animation assignments in both engines. View differences remain.
* The gun rack at entity 1938 equipped a blaster in both games. A separate disruptor approach changed the selected weapon in NicJK only. That approach stopped outside the intended bounds and needs a repeat.
* The compiled test in `test-unarmed.cjs` checks spawn flags, arrival, checkpoint selection, weapon transitions, landing, torso holds, dead players, vehicles, NPCs and ordinary multiplayer behavior. Run it with the checkout path and a fresh output .cpp path, then compile and run with assertions enabled.

## Rax’s retreat

The first contact with Rax at 2029 must precede the retreat volume at 207. Walking across an edge of the bounding box did not start the scene. The center approach reached the actual volume. Both games [played the retreat](NicJK-Rax-Retreat.csv) for 6,400 ms with six identical camera commands and no dialogue. 113 of 122 sampled views passed. NicJK’s player died after camera disable, while OpenJK survived the route. This counts as a matched camera sequence only.

Visible clients used the male nicsithsidious_vanilla profile with saber_sidious_hd when equipped. The openings and skip repeat used stock humanoid animations. The retreat pair kept the model’s own animation configuration. Skill was set to easy. These tests use teleports to approach the map’s own triggers, without invulnerability, forced scene calls or rewritten outcomes. They do not establish uninterrupted campaign completion.
