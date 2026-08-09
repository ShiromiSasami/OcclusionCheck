# OcclusionCheck

Developed with Unreal Engine 5

## Runtime Occlusion Detection

`URuntimeOcclusionCheckComponent` (`Source/OcclusionCheck/RuntimeOcclusionCheckComponent.h/.cpp`) periodically
captures a low-resolution scene-depth cubemap around its owning actor and reduces it to a smoothed
`OcclusionRatio` / `bIsEnclosed` state, used to detect whether the actor is in an enclosed space or in
the open. It replaces the previous separate `USyncRuntimeOcclusionComponent` and
`UAsyncRuntimeOcclusionComponent` classes with a single component and two independent toggles:

- **`bUseAsyncReadback`** (`Occlusion|Performance`) — `true`: non-blocking GPU→CPU readback, spread
  across however many frames the copy takes. `false`: blocking readback that stalls the game thread on
  every capture.
- **`bCaptureAllFacesPerTrigger`** (`Occlusion|Performance`) — `true`: capture and aggregate all 6 cube
  faces on every movement trigger (one fresh sample per trigger, more render cost). `false`: round-robin
  one face per trigger (cheaper per trigger; the 6 faces making up one aggregate sample may lag behind
  each other by up to ~6x `MinCaptureMoveDistance`, which is smoothed out via `SmoothingSpeed`).

All 4 combinations of the two toggles are supported. Internally the component always captures with 6
independent, world-axis-fixed `USceneCaptureComponent2D`s rather than a single
`USceneCaptureComponentCube`, since a cube capture always renders all 6 faces in one burst and can't
honor `bCaptureAllFacesPerTrigger = false` cheaply.

### Supporting classes

- `FCubeFaceAggregator` — shared 6-face aggregation/debug-mask state, fed by both readback paths below.
- `FCubeDepthSyncReadback` — blocking single-face readback (used when `bUseAsyncReadback = false`).
- `FCubeDepthAsyncReadback` — non-blocking single-face RHI readback (used when `bUseAsyncReadback = true`).
- `FCubeDepthFaceReduction` — shared per-face depth→open/occluded reduction and debug-mask layout logic.

### Blacklist

`Occlusion|Blacklist` exposes properties to reduce what each face capture has to traverse, applied once
from `BeginPlay` (not re-applied if changed at runtime):

- **`BlacklistActors`** — actors excluded from every face's depth capture (set as `HiddenActors` on all
  6 `FaceCaptures`).
- **`bHideParticles` / `bHideFoliage` / `bHideSkeletalMeshes` / `bHideTranslucency` / `bHideDecals`** —
  per-category `ShowFlags` toggles applied to all 6 `FaceCaptures`.

### Migrating existing Blueprints

`USyncRuntimeOcclusionComponent` and `UAsyncRuntimeOcclusionComponent` have been removed. Any Blueprint
that referenced one of them (e.g. `BP_ThirdPersonCharacter`) will lose that component reference on load
and must be manually fixed up in the Blueprint editor: add `URuntimeOcclusionCheckComponent` in its place
and reconfigure its exposed properties (`SkyDistance`, `MinCaptureMoveDistance`, the two toggles above,
etc.). This step cannot be automated from source and must be done once per affected Blueprint.

`URuntimeOcclusionComponent` was itself renamed to `URuntimeOcclusionCheckComponent`. Any Blueprint that
already had the old-named component added will lose that reference on load as well, and needs the same
manual re-add/reconfigure treatment described above.
