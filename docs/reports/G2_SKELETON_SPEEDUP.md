# Ghoul2 skeleton speed-up on the dedicated server (`g2_fastBones`)

## In short

- **What was slow.** Every time the game asks the engine where a bone is (saber blade, hand, head,
  feet) or traces a saber against a player model, the dedicated server rebuilds that player's
  skeleton. With 31 bots this happens about 50 times per frame for bolts and 6 to 10 times per
  frame for saber hit tests. Most of the time did not go into new work: the same bones were posed
  again with exactly the same inputs within the same frame, the same collision mesh was
  transformed again for every saber trace against the same player, and every Ghoul2 call looked
  its models up by file name (a case-insensitive hash and string compare, plus a cvar lookup by
  name) several times.
- **What changed.** With `g2_fastBones 1` the server keeps what it computed and reuses it only when
  every input is bit-identical: a bone pose when its parent's pose, its animation entry, the time,
  the root matrix and the animation file are unchanged; a surface's transformed collision vertices
  when the mesh, the scale and every bone they depend on are unchanged; a model handle while the
  model table is unchanged. Nothing is approximated; no maths was reordered. `g2_fastBones 0` runs
  the original code.
- **Measured result** (Release build, 31 bots, same server switching between the two settings every
  20 s, section 4): whole server frame **-5.1% / -4.7%** on naboo_theed (40 / 125 Hz) and
  **-7.0% / -8.6%** on mp/ffa3; game simulation -9% to -13%; Ghoul2 bolt time -27% to -31%, Ghoul2
  collision time -21% to -45%, Ghoul2 animation-state calls -49%.
- **Exactness.** `g2_fastBonesVerify 1` computes everything that would have been reused anyway and
  compares it bit by bit. Over six 10-minute runs (two maps x three saber systems) there were
  **0 differences** (section 5). The default is now `g2_fastBones 1`.

## 1. Where the time went (profile)

Dedicated server, RelWithDebInfo, mp/ffa3, 31 bots, `sv_fps 40`, original code, the built-in stack
sampler (`com_sampleProfile 1`, 24,303 samples inside `SV_Frame`) and new skeleton counters
(`SVPROF g2skel` lines, below). Shares are of the whole server frame. RelWithDebInfo does not inline
small helpers such as `DotProduct`, so the vertex transform looks somewhat bigger than in Release.

| Where | share of server frame | what it is |
| --- | ---: | --- |
| saber position update (`WP_SaberPositionUpdate`, incl. the hit tests it starts) | 41.5% | |
| - saber collision `CheckSaberDamage` (incl. traces) | 23.3% | |
| Ghoul2 collision `G2API_CollisionDetect` | 13.6% | |
| - collision vertex transform `G2_TransformModel` / `R_TransformEachSurface` | 9.5% | every vertex of the player's trace LOD, for every saber trace that reaches the model |
| - triangle tests `G2_TraceModels` | 3.3% | |
| Ghoul2 bolts `G2API_GetBoltMatrix` | 9.5% | |
| **model lookup by name `G2_SetupModelPointers`** (all Ghoul2 calls) | **7.9%** | `RE_RegisterServerModel` 4.6% (hash with `tolower`, `Q_stricmp`), `Cvar_VariableIntegerValue("dedicated")` 2.3% |
| bone posing `CBoneCache::EvalLow` (all callers) | 3.6% | quaternion decompress 0.9%, 3x4 multiply 0.7%, bone-list search 0.1%, animation timing 0.1% |
| surface bolts `G2_ProcessSurfaceBolt2` (saber tags) | 3.2% | includes posing the bones they read |
| `G2API_SetBoneAngles` (incl. its model lookups) | 4.0% | |
| model sort, world matrix, skeleton setup | 1.3% | `G2_Sort_Models` 0.7%, `G2_GenerateWorldMatrix` 0.4%, `G2_TransformGhoulBones` 0.2% |
| allocations inside Ghoul2 | < 0.5% | none per frame worth changing |

Skeleton counters, same run, per frame:

| | skeleton builds | bones posed | of which bit-identical to that bone's previous pose | collision vertices |
| --- | ---: | ---: | ---: | ---: |
| bolts (saber, hands, head, feet) | 50 | 520 | 117 (22%) | - |
| collision (saber hit tests) | 6-10 | 280-430 | about 2/3 | 9,400-16,000 |

So the redundant work was: (1) the name lookups, pure overhead; (2) repeated collision transforms of
an unchanged pose (each player is usually hit-tested by several saber traces per frame); (3) bones
posed again within the same frame with the same inputs (the skeleton is rebuilt after every bone
angle change, and for every collision test). Bones nobody reads were already skipped: the bone
cache is lazy and poses a bone only when something reads it. The pose maths itself (quaternion
decompress, lerp, multiply) is a small part.

## 2. What changed

All in the dedicated server's Ghoul2 code (`codemp/rd-dedicated/`, compiled only into
`nicjkded`). The client renderers (`codemp/rd-vulkan`, `codemp/rd-vanilla` = rd-nicjk, `codemp/rd-rend2` /
`shared/rd-rend2`) have their own copies of the Ghoul2 code and were not touched, so client rendering cannot change. `codemp/qcommon/com_profile.h`,
`server/sv_main.cpp` and `server/sv_init.cpp` only gained counters and the report call.

1. **Bone pose reuse** (`tr_ghoul2.cpp`, `CBoneCache::EvalFast`). `G2_TransformBone` is a pure
   function of: the incoming frame/blend state (the root's is reset by `G2_TransformGhoulBones`,
   every other bone's is its parent's outgoing one), the parent's final matrix (the root uses the
   root matrix), the bone's first bone-list entry (the fields `boneNumber` .. `boneBlendStart` and
   `newMatrix`), the evaluation time (read only when there is an entry), the animation file and
   `HackadelicOnClient`. Each pose stores those inputs, its outputs, and a version number that
   changes whenever the outputs change bitwise. A bone is reused when all inputs compare equal
   bitwise (`memcmp` / integer compares, the parent by its version). The one side effect of the
   original, `G2_TimingModel` clearing animation flags when a non-looping animation ends, is
   handled by not storing a key for a pose whose evaluation changed its entry. Switching
   `g2_fastBones` off and on, or a different animation file, drops all stored poses.
2. **Collision transform reuse** (`G2_VertCacheBegin` / `G2_VertCacheEnd`, called from
   `R_TransformEachSurface`). A surface's transformed vertices depend on the mesh, the scale and the
   final matrices of the bones its vertex weights read. The bones are evaluated first (exactly the
   bones the vertex loop reads; order does not matter because each pose depends only on its own
   parent chain and entry), and if the surface, the scale bits and all bone versions equal those of
   the stored transform, the stored vertices are copied into the freshly allocated vertex space. The
   vertex-space allocations are unchanged, so everything downstream sees the same memory layout.
3. **Model handle cache** (`G2_API.cpp`, `G2_RegisterModelForSetup`). For an already registered
   name `RE_RegisterServerModel` only returns the handle from its table, so a handle it returned for
   the same name (byte for byte) is reused while the table is unchanged (`tr_modelHashGeneration`,
   bumped whenever a model is added or the table is cleared). Failed lookups are not cached (they
   retry as before). The `dedicated` cvar is read through `com_dedicated` instead of by name.
4. **No shared scratch in the posing code.** The function-static scratch matrices and loop variables
   of `G2_TransformBone` are now locals (same results). Preparation for posing on several threads;
   what is still global is listed under limitations.

No SIMD was added: after the reuse the remaining pose maths is a few percent of the frame, and a
packed version would only be allowed with identical per-lane operations; it was not worth the risk
for this round. Compiler settings are unchanged (MSVC default `/fp:precise`, x64 SSE2; no new
floating-point code paths).

## 3. Cvars

| Cvar | Default | Meaning |
| --- | --- | --- |
| `g2_fastBones` | `1` | Dedicated server: reuse bone poses, collision vertex transforms and model handles whose inputs are bit-identical. `0` = original code. |
| `g2_fastBonesVerify` | `0` | With `g2_fastBones 1`: compute everything that would be reused anyway, use the freshly computed result, and compare bit by bit. Prints `G2FAST` lines once a minute and at server shutdown (poses, reused, verify checks, differences, for bones, collision surfaces and model lookups) and `G2FAST verify DIFF` for the first differences. Slower; for testing. |

`sv_profile <s>` now also prints `SVPROF g2skel` lines: skeleton builds, bones posed, bones posed
with a result identical to their previous pose, poses reused, collision vertices transformed and
reused, per frame, split by bolts / collision / animation calls.

## 4. Measured result

Release build, 31 bots (the user's roster), FFA with sabers, `tools/server_perf_interleave.ps1`:
one server, `g2_fastBones 0` and `1` switched every 20 s, six cycles, 5-second windows (17-18 per
setting), windows overlapping a switch dropped. ms per frame; p99 = mean of the windows' 99th
percentiles. "saber position" and "saber collision" are the `g_profile` zones (self time), the g2
rows the engine-side `sv_profile` parts.

| | naboo_theed 40 Hz | | mp/ffa3 40 Hz | | naboo_theed 125 Hz | | mp/ffa3 125 Hz | |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| | orig | fast | orig | fast | orig | fast | orig | fast |
| whole frame avg | 6.565 | 6.229 (-5.1%) | 5.791 | 5.386 (-7.0%) | 4.423 | 4.213 (-4.7%) | 4.388 | 4.012 (-8.6%) |
| whole frame p99 | 16.73 | 14.88 | 13.41 | 12.09 | 8.16 | 8.23 | 12.29 | 8.58 |
| game simulation avg | 3.643 | 3.313 (-9.1%) | 3.875 | 3.425 (-11.6%) | 2.455 | 2.258 (-8.0%) | 2.968 | 2.575 (-13.2%) |
| game simulation p99 | 9.67 | 9.03 | 10.09 | 8.49 | 4.76 | 4.97 | 9.67 | 5.76 |
| saber position avg / p99 | 0.936 / 2.33 | 0.667 / 1.57 | 0.939 / 2.39 | 0.710 / 1.76 | 0.637 / 1.29 | 0.467 / 0.90 | 0.725 / 1.69 | 0.558 / 1.21 |
| saber collision avg / p99 | 0.793 / 2.46 | 0.719 / 2.09 | 1.365 / 4.74 | 1.064 / 3.57 | 0.525 / 1.29 | 0.500 / 1.21 | 0.918 / 3.06 | 0.748 / 2.04 |
| g2 bolts avg / p99 | 0.512 / 1.25 | 0.353 / 0.80 | 0.529 / 1.28 | 0.384 / 0.85 | 0.362 / 0.74 | 0.258 / 0.51 | 0.423 / 1.15 | 0.315 / 0.67 |
| g2 collision avg / p99 | 0.145 / 1.40 | 0.080 / 0.82 | 0.844 / 3.79 | 0.515 / 2.44 | 0.062 / 0.64 | 0.049 / 0.55 | 0.530 / 2.80 | 0.357 / 1.39 |
| g2 animation calls avg | 0.222 | 0.112 | 0.201 | 0.104 | 0.145 | 0.074 | 0.158 | 0.081 |
| bot AI avg | 2.941 | 2.939 | 1.945 | 1.992 | 1.969 | 1.956 | 1.425 | 1.444 |

Reuse rates over the same runs (counted while `g2_fastBones 1`): bone poses reused 25% (naboo) /
34-37% (ffa3); collision surfaces reused 61-63% (naboo) / 66-67% (ffa3). With the reuse on, the
bones still posed per frame are almost all genuinely new (the "identical to the previous pose"
counter drops from ~117 to ~1 per frame for bolts).

The frame p99 at naboo_theed 125 Hz did not improve (8.16 vs 8.23); the hitches there are not in
Ghoul2. Bot AI is unchanged, as expected.

## 5. Exactness

- By construction: a stored result is used only when every input of the computation is
  bit-identical (section 2); comparisons are bitwise, never float compares.
- Verified: `g2_fastBonesVerify 1` recomputes everything that would be reused, keeps the fresh
  result (so the game runs the original numbers) and compares. Release build, 31 bots, 10 minutes
  each (`tools/server_perf_interleave.ps1` with one setting), `g2_fastBones 1 g2_fastBonesVerify 1`
  from the start:

| Map | Saber system | sv_fps | Bone poses compared | differences | Collision surfaces compared | differences | Model lookups compared | differences |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| naboo_theed | default | 40 | 2,997,040 | 0 | 343,318 | 0 | 11,812,087 | 0 |
| naboo_theed | `g_mb2manualblock 1` | 40 | 3,859,185 | 0 | 608,269 | 0 | 12,042,933 | 0 |
| naboo_theed | `g_jk2_102sabersystem 1` | 20 | 229,294 | 0 | 0 (*) | 0 | 4,427,620 | 0 |
| mp/ffa3 | default | 40 | 6,916,964 | 0 | 2,329,466 | 0 | 12,463,582 | 0 |
| mp/ffa3 | `g_mb2manualblock 1` | 40 | 8,961,124 | 0 | 3,390,596 | 0 | 12,836,052 | 0 |
| mp/ffa3 | `g_jk2_102sabersystem 1` | 20 | 414,198 | 0 | 0 (*) | 0 | 4,687,249 | 0 |

"Compared" counts only results that would have been reused (the rest are computed anyway). (*) The
JK2 1.02 saber system does not run Ghoul2 hit tests (no collision surfaces were transformed at all),
so only bolts and animation calls are exercised there. The bots fought throughout (several hundred
kill-related log lines per run).

The client renderers were rebuilt (Release: rd-vulkan, rd-nicjk, rd-rend2, cgame, ui, client) to
check that the shared header change (`com_profile.h`) compiles; their Ghoul2 code is unchanged, so
their output cannot differ.

## 6. Limitations and notes

- Only the dedicated server (`nicjkded`) has this. A listen server (the client executable hosting
  a game) uses the client renderer's Ghoul2 copy, unchanged.
- Remaining shared state that stops posing on several threads: the world matrices set per call
  (`worldMatrix`, `worldMatrixInv`, declared in the shared `ghoul2/g2_local.h`), the server's
  collision vertex heap (`G2VertSpace`), the surface-override quick lookup in
  `G2_FindOverrideSurface`, the model lookup cache and the counters. The bone posing itself
  (`G2_TransformBone`, `EvalLow`, `EvalFast`) no longer uses any function-static scratch.
- Memory: each player's bone cache now holds the inputs of each pose (about 200 bytes per bone) and
  one copy of its collision vertices at the trace LOD (tens of KB per player model).
- Portability: no new intrinsics or compiler flags; `offsetof` on `boneInfo_t` (standard layout);
  only C++ files changed (the MSVC `/we4013` check concerns C files).
