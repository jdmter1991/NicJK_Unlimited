# Academy5 actor and lighting checks

NicJK now sends SET_MORELIGHT through the existing one-bit entityState.userInt1 field for campaign NPCs. Both the Vulkan and OpenGL renderers use the SP ambient contribution for RF_MORELIGHT, raising it from 32 to 96 times the renderer's identity light. The separate multiplayer item tint is unchanged. The retail scripts contain 130 settings across 38 files. This pass only exercised the Academy5 intro.

The test used visible 1280 × 720 clients, normal time and a male nicsithsidious_vanilla/default. The game archive matched SHA-256 AB0898F09CDEBAA92C88F32CECD3540ED0BA86F9144B67D9210BA828A9B1AAAD. Both NicJK runs used japro-assets.pk3. The stock run restored the three retail animation files in a higher-priority overlay. The configured run used the installed per-model settings and MD archive. Nothing was deployed to Steam.

## Configured run

- All 115 compared events matched OpenJK SP. The maximum absolute timing difference was 100 ms. All 15 animation requests appeared in the client samples.
- Luke, the player double and Kyle each received the scripted lighting flag in all 173 of their respective sampled frames. All 14 spoken cues had readable talking poses, including the player's four lines. The player received 13 close and 13 open eyelid commands. These are command and bone checks, not a visual check of each eyelid or phoneme.
- Luke's four target assignments were present. Median absolute yaw differences for the four intervals ranged from 3.2 to 6.4 degrees. Several sideways looks between the player and Kyle merit review. The head turn is clamped, including the player's over-the-shoulder look near the exit. One player cue was immediately cleared before it could be sampled. No pose offsets were added for this scene.
- The player double moved approximately 259 world units and Luke moved 337. Kyle stayed at his script mark. His hand moved about 50 units. Different poses, lighting, subtitle settings, and capture times can change the appearance of the comparison images.

## Reproduction

Run the paired runner for academy5 at speed 1 with a new tag. Repeat with -UseModelConfig. Compare routes.csv, lighting.csv, speech.csv, actors.csv, gaze.csv and pose-review.csv. Use a matching game module, client game module and renderer from this revision. Older traces lack the lighting bit and report it as unrecorded.
