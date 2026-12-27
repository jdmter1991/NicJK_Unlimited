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

## Reproduce from local data

Use the existing ROTS conversion environment with NumPy. Prepare the decoded inventory and the five-style review with their original matching inputs. Run these commands from `tools/rots`.

```
python -m rots_core.animforge EXTRACTED JA_BASE INVENTORY/clips.csv REVIEW OUTPUT --cache CACHE
python -m rots_core.forge_plans OUTPUT JA_AnimForge-picks.json PLANS
```

The first command writes a local page and compressed resources. Its optional phases run in order with `--part rots`, `--part ja`, `--part motion`, `--part extra` and `--part page`. The second command validates the exported choices and writes a separate proposal file per chosen moveset. Keep generated output local. Only the implementation and synthetic tests belong in the source archive.
