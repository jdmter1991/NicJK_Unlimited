# JA_AnimForge

JA_AnimForge is an offline animation picker. It makes no changes to the game. A pick is a proposal for a particular character library and JA slot. You can compare the same ROTS attack with any JA style. The whole source clip and its own duration are the default. The JA reference never limits the length of a new proposal.

## Use the picker

Open **JA_AnimForge.html** in a browser with WebGL 2 and DecompressionStream. Keep its ForgeData folder alongside the page. The portable shortlist embeds its own data.

The full review includes 1,417 stock JA slots and nine NicJK additions. There are 2,273 source motions. Use **JA previews only** for the 1,580 that also have a full JA conversion. The other 693 still play on the source body beside JA. Disable **Saber guides** to inspect unarmed motion. The guides show attachment directions, and can appear during actions that would hide the weapon in game.

1. Choose a destination such as `rots_humanoid_anakin` or `rots_humanoid_obiwan`. The latter maps to the existing Obi-Wan source set named `obi`. These names separate decisions without renaming any assets.
2. Choose a style and JA slot. **All JA slots** also exposes transitions, recoveries, specials, locomotion and other animations. Choose **All actions** to see everything in the selected style. Search by slot name or filter by action, including stances, blocks, parries, starts, returns, airborne moves, walking and running. Shared slots can appear in several styles. An edit to one shared slot in a moveset applies wherever that slot is used. **All JA slots** with **All actions** also shows unclassified and non-combat actions. Inclusion in the catalogue does not guarantee that a style invokes a slot in normal play.
3. Pick a full clip using its folder, source name, character or gameplay sequence. The JA and ROTS animation selectors sit side by side. The selected moveset limits the ROTS list to that character by default, using clip names and grapple roles. Obi-Wan and his older version have separate lists. **Show all characters** widens the current category without changing the destination. Turn it off to return to the selected character. Empty categories stay empty. Opening an explicit cross-character saved pick or loading a different character’s donor enables the broader view. Changing movesets releases a pinned source outside the new scope. Changing JA actions automatically filters ROTS clips by motion name and favors the destination actor. Stances favor combat idles. **ROTS action** can be changed independently. **Similar actions** restores the automatic match. A saved choice or pinned clip takes priority. If there is no corresponding category, browse the full list. Categories are suggestions, not gameplay checks. **Clear filters** removes action, search, folder and preview restrictions within the current character scope. Use **Pin source** when changing the destination slot to try the same motion elsewhere.
4. Choose the middle pane. **Full motion on JA** uses an uncut conversion with JA proportions for clips with a compatible body and verified source binding. **Earlier JA fit** shows the earlier JA-timed excerpt, which can deliberately resemble stock. **Load pick** retrieves the complete original behind that excerpt. The tool shows a two-pane comparison when a full conversion has not been generated. No motion is substituted for a missing one.
5. Use **Pick full ROTS**, **Pick excerpt**, or **Keep JA**. Add a note before picking. One slot in one moveset has one active choice. A new pick for the same key replaces that choice. Clear removes only the current choice. Saved picks jump back to their destinations.
6. **Export decisions** before closing, moving or updating the page. Import validates the source and stock fingerprints and merges choices. The browser may isolate storage for different local files. A proposal is not permission to install or publish an asset.

## Browse, edit and combine moves

ROTS clips are grouped by performer, with the destination character first. Each group has a star for a suggested starting point based on the earlier shortlist, the action name, the guard direction and preview availability. Suggestions are never saved automatically. Readable names use clip IDs and sequence metadata, including inferred labels for abbreviated names. Check the original ID below the full name when two variants look alike.

- **Full moves & combos** shows complete attack, Force and grapple sources alongside gameplay recordings. **Recorded moves** isolates 133 single-action recordings. **Recorded combos** isolates 272 chains with multiple attack sequences. These are counts of recorded actions, not guaranteed hits. **Show all characters** widens the scope.
- Ten characters have recorded attack chains. Human-rig variants share their source character. A moveset with no recording can use its uncut motions and browse other characters' chains. The 29 Grievous recordings are native-only. The other 376 recordings have both previews.
- Replays sample the recorded animation phases at 60 Hz with per-transition blends. Segment buttons jump to the beginning of each step. Source IDs show when a character uses another character's motion. A sequence may leave an attack before its individual clip ends, as recorded. Use the ordinary clip list to inspect every frame. Root travel uses the recorded path on the source rig. Playback approximates the game's skeletal blending. It does not simulate hit detection, live opponent reactions, input branching, camera or gameplay logic.
- **Edit anim** previews a full left/right mirror or a leg-only mirror on the two ROTS motion panes. Full mirror also reflects blade guides and travel. Legs-only edits anchor at the original hips. This option needs a left and right leg hierarchy. Vanilla remains the reference. Edits are proposals and never overwrite source assets.
- **Favorite** stores the complete motion, JA slot, mirror option and timing. **Favorites** is shared across movesets. Choose **NicJK · Custom humanoid** or any target, then open Favorites. **Preview** recalls the original JA slot. **Use current slot** keeps the selected JA slot. Review, then use **Pick full ROTS** or **Pick replay**. Assigning the same target and slot replaces its prior pick. Favorites remain separate.
- **Export decisions** includes favorites and assignments. Import checks the source and timing before merging. Keep the matching library and combos.json beside the picker when generating plans. An export is a review plan. It does not create a finished GLA or change the live game.

## Read the clocks

The three panes loop independently. Each has a pause button, a position slider and a viewing multiplier. **Restart all** resets the three clocks. The large scrubber compares elapsed time, holding any shorter pane at its last frame. Slow playback for inspection affects the viewer only.

- **Vanilla JA** includes the start, cut and return by default on the 49 directional attacks. The slot menu shows the cut timer. Uncheck **JA start + return** to isolate it. Other slots use nominal animation.cfg times.
- **Full motion on JA** uses every source tick. It is an isolated retarget with arm calibration, without the old JA seam targets or weighted stock-pose fitting. This shows how the converted motion reads on a JA body.
- **Full ROTS** uses its measured source skeleton and authored pose clock. A 44-tick clip spans 43 intervals at 60 Hz. The source rig can display its root path. For a paired motion this is one role.
- **Original ROTS speed** retains the full duration. Fine adjustment divides duration by the chosen multiplier. The two optional matching modes use either the cut or the whole JA attack as a timing reference. None of the three modes drops source poses. **Pick full ROTS** stores the complete source path, digest, first and last tick, effective multiplier and requested duration.
- **Pick excerpt** saves only that identified historical cut. Use this explicitly if the constrained version is desirable.

For example, the Medium overhead starts for 239 ms, cuts for 199 ms and returns for 806 ms. Anakin's complete donor spans about 717 ms. Its ordinary full pick remains 717 ms. At half speed it lasts about 1,433 ms even though this exceeds the 1,244 ms JA sequence. The earlier fit uses ticks 10–27 and the 199 ms JA cut timer.

## Limits

These are pose previews. In-game blends, model scale, collision, root travel, flight, blade activation, hilt geometry and counterattacks can change the result. A complete move can include its own preparation, follow-through or multiple strikes. Do not automatically sandwich that motion between JA start and return clips. Evaluate the full choreography and then determine movement, interruption, recovery and hit windows on the server and client. A robot, cinematic or partnered action may be unsuitable for JA combat. The character shown in the JA model selector does not change the destination moveset.

## Comparing full poses

Use **Full motion on JA** to review the same samples as the native pane. Shared combo segments use the actual performing character's binding. The converter estimates leg and torso scales independently, fits the collar and arms, and preserves the source blade direction and detached weapon travel. The earlier fitted passages use the original experiment. They do not inherit this solve.

Auxiliary face and cloak tracks can lack a complete body performance. A two-arm skeleton cannot reproduce four arms. The preview may show a built-in hilt even when the source has no blade. Joint comparisons measure pose, not cloth, skin weights or actual contact. Inspect extreme spins and unusual proportions from multiple angles before accepting a move.

## Shoulder and head checks

Shoulder height is measured from the neck along the moving chest's up axis. The converter transfers the change from each actor's own neutral stance. It retains a small portion of the original position difference to preserve the silhouette. This lets a guard rise on one side and works when the torso leans or rolls. Bent arms absorb some of the shift while upper arm and forearm lengths remain fixed. A bounded translation moves the neck, skull and face together without turning the gaze.

In the audit CSV, shrugMean and shrugPeak measure the absolute difference in that shoulder movement, in game units. shrugTick is the zero-based frame with the largest difference. tiltError compares left and right elevation, and shrugStep measures the largest one-frame change in the error. lookMax and headUpMax compare the two head axes in degrees. upperArmStretch and forearmStretch measure the largest absolute deviation from JA rest lengths after packing. Raw joint distances can increase because the skeletons have different shoulder heights. Check the arms against the collar as well as against the source grip.

## Reach and extreme poses

A nearly straight arm has little remaining reach. The solver allows the shoulder to move forward in the chest plane before fitting the native wrist target, and limits elbow extension near lockout. Short rigs use separate hip anchors so leg scaling does not widen the pelvis. During an inverted flip the vertical offset blends toward head clearance. If the source spine segment shortens below 70% of its neutral length along its local axis, the JA torso bends forward instead of reversing its bones. This approximates a compressed pose while keeping rigid spine lengths and preserving the head rotation.

The audit records compressedTicks, invertedTicks, headWorldZ (mean absolute vertical head error), and wristStep (the peak change in pelvis-relative wrist error). wristStepTick is the zero-based frame following that change. These measurements identify poses worth inspecting at real speed and frame by frame.

## Elbow flexion with a fixed grip

The hand targets, including the second hand on a shared hilt, are solved before the elbows. For rigid arm bones, the distance from shoulder to wrist determines the bend. The solver allows up to 1.92 units of collar movement to recover the source span. Vertical travel is restricted to the interval between the previous shoulder height and the native elevation on JA. The remaining elbow position on the circle around the arm axis balances the direction of both segments.

In the audit, bend measures the mean absolute difference in elbow flexion across both arms in degrees. bendMax is the largest individual error, bendTick is its zero-based frame and bendStep measures the largest change in signed error between consecutive samples. The older elbowAngle and wristAngle columns compare segment directions. They measure different things from flexion. Inspect peak frames in the context of neighboring poses, especially during fast two-handed moves.

## Idle shoulders and cloak overlays

Mace's alternate idle and Vader's four idle guards use a slightly lower inner collar. Face and neck move together, with the original gaze and hand targets. For extreme reaches the last elbow correction moves horizontally along the chest by at most 0.55 units within the total collar budget.

The picker omits static T-pose layers from Anakin and Vader cloak files. It checks body transforms through the entire clip, including alternate character bindings. The moving Valor layer stays available. Archived entries retain their original IDs for existing plans and favorites. Previously saved cloak-only favorites can be removed or exported but cannot be previewed as attacks. Rebuild fidelity and the page together to refresh this filter.

## Choreography review

Choose **ROTS choreography picks** or press **Next pick** to start a comparison. The review keeps your destination moveset, opens all characters, clears the search and pin, and plays the full source at original speed in three panes. Choose NicJK as the destination for a mixed library. Browsing does not commit a replacement. **Pick full ROTS** or **Pick replay** saves a decision for the destination and JA slot. Alternatives for the same slot compete for one decision. Shared guards and katas affect multiple styles.

The review draws on the contrasting attack and counter rhythms of Revenge of the Sith. The 37 proposals span 33 JA slots. A source may appear under several styles. Two additional Staff entries are step studies only. They do not supply a staff grip. Smaller local libraries omit unavailable comparisons.

For directional cuts the screening measure compares the blade tip displacement in the front plane over four sample intervals, favoring fast strokes in front of the body. The second blade is checked independently for Dual. This is a direction check only. Preview the full entrance, recovery, feet and both hands before choosing. Timing and collision in the game still require testing once replacements are selected.

## Browsing ROTS actions

Choose a moveset and a JA action to see related ROTS clips. The ROTS category menu shows counts for the moveset and conversion filter before text and folder filters. Categories overlap. The clip list groups results by performer and motion, with a star for the top suggestion per performer. All ROTS actions browses individual clips. Recorded moves and Recorded combos show gameplay sequences. Facial and cloak layers have their own categories.

The JA preview aligns the stock primary emitter to the source blade while preserving the grip pivot. Mace's native guide uses the original base and tip attachments. JA retains its 40-unit blade, so matching directions can still produce different tip positions. The audit reports blade direction in degrees, hilt axis separately, and grip, emitter and tip offsets in model units. Native guides without measured markers use 0 and 40. The initial arm pass can shift the upper torso by up to 0.70 units. If either elbow still differs by more than 6.35 degrees before compression, the solver tests a shared height correction within 0.60 units and independent shoulder slides within 1.45 units in the chest plane. The neck follows their midpoint to preserve relative shoulder height. Hand targets and blade directions stay fixed during fitting. Local joint compression can introduce small differences in the final preview. Check the packed bendMax and bendStep values for residual error and sudden changes.

## Reproduce from local data

Use the existing ROTS conversion environment with NumPy. Prepare the decoded inventory and the five-style review with their original matching inputs. Run these commands from `tools/rots`.

```
python -m rots_core.animforge EXTRACTED JA_BASE INVENTORY/clips.csv REVIEW OUTPUT --cache CACHE
python -m rots_core.forge_combos INVENTORY/gameplay.csv RECORDINGS_DIR OUTPUT EXTRACTED CACHE
python -m rots_core.animforge EXTRACTED JA_BASE INVENTORY/clips.csv REVIEW OUTPUT --cache CACHE --part fidelity
python -m rots_core.animforge EXTRACTED JA_BASE INVENTORY/clips.csv REVIEW OUTPUT --part page
python audit_fidelity.py OUTPUT metrics.csv
python -m rots_core.forge_plans OUTPUT JA_AnimForge-picks.json PLANS
```

The first command writes a local page and compressed resources. Its optional phases run in order with `--part rots`, `--part ja`, `--part motion`, `--part extra`, `--part fidelity` and `--part page`. After adding recorded combos, rerun fidelity and page to include their character-specific bindings. The audit checks duration, sample count and finite values and reports deviations after packing and unpacking JA frames. The final command validates the exported choices and writes a separate proposal file per chosen moveset. Keep generated output local. Only the implementation and synthetic tests belong in the source archive.
