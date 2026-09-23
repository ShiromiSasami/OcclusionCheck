# OcclusionCheck

Developed with Unreal Engine 5 (5.8). Both targets build with
`DefaultBuildSettings = BuildSettingsVersion.V7` and `IncludeOrderVersion = Unreal5_8`, so the module
compiles under UE's current defaults: undefined identifiers in `#if`, missing return values, dangling
references and unreachable code are errors rather than silently accepted.

Source layout under `Source/OcclusionCheck/`:

```
Source/OcclusionCheck/
├── OcclusionCheck.h/.cpp, OcclusionCheck.Build.cs  # module entry point and build rules
├── Shared/       # logic shared across multiple occlusion detection methods
├── CubeDepth/    # scene-depth cubemap capture and reduction (runtime + bake)
├── Trace/        # sphere line-trace occlusion sampling
├── Probe/        # Lightmass-baked probe (volumetric lightmap / volume lighting sample) sampling
├── Bake/         # editor-time occlusion bake data asset, bake volume, and the grid math they share
├── Components/   # actor components exposing each detection method at runtime
└── Tests/        # automation tests for the shared logic above
```

Files include each other by module-root-relative path (`#include "CubeDepth/CubeFaceAggregator.h"`),
so `OcclusionCheck.Build.cs` adds `PublicIncludePaths.Add(ModuleDirectory)`. Without it the module
root is not an include path at all -- the flat layout only ever resolved through the includer's own
directory, and `BuildSettingsVersion.V7` also drops the legacy recursive public include paths.

## Runtime Occlusion Detection

`URuntimeOcclusionCheckComponent` (`Source/OcclusionCheck/Components/RuntimeOcclusionCheckComponent.h/.cpp`) periodically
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

Both toggles are read per capture trigger, so flipping them at runtime takes effect immediately -- with
one deliberate exception: switching `bUseAsyncReadback` off while a readback is still in flight keeps
that request on the async path until it completes, because its reduce command writes the shared face
aggregator from the render thread and the blocking path writes the same aggregator from the game thread.
The blocking drain resumes from the next trigger. `SkyDistance`, `CubemapResolution` and the blacklist
properties below are likewise re-applied per trigger rather than only at BeginPlay, so editing them mid-play
takes effect -- `SkyDistance` in particular drives both the captures' culling distance and the open-sky
threshold, and letting the culling distance fall below the threshold would silently read as open.
The threshold is not redundant with the culling distance: culling is tested against primitive *bounds*,
so one large mesh running from underfoot to the horizon is kept and drawn whole, far texels included.
Only the per-texel comparison can call those open -- "was anything drawn here?" would read an outdoor
horizon as enclosed, and whether it does would depend on how the level chunks its geometry. A `CubemapResolution` change
is held back until any in-flight readback has drained, since replacing a render target under it would
leave the queued render command pointing at a freed resource.

`bShowDebug` is read per capture too, and it gates the debug mask at the source rather than only at
draw time: the cube-face mask costs an extra branch, a cell-coordinate computation and an `FColor`
store per texel inside `FCubeDepthFaceReduction`, then two copies of the whole cross image plus a
transient-texture upload per readback. Since the flag is off by default, none of that is paid in
normal use -- and turning it off again stops the uploads rather than leaving the last image being
re-pushed to the GPU forever. Turning it back on rebuilds the mask one face at a time as the faces
cycle through, so the panel fills in over the next few captures rather than appearing complete at
once.

All 4 combinations of the two toggles are supported. Internally the component always captures with 6
independent, world-axis-fixed `USceneCaptureComponent2D`s rather than a single
`USceneCaptureComponentCube`, since a cube capture always renders all 6 faces in one burst and can't
honor `bCaptureAllFacesPerTrigger = false` cheaply.

### Supporting classes

- `FCubeOcclusionSample` (`CubeDepth/CubeOcclusionSample.h`) — the result value, and the one definition
  of what a valid debug mask is. `MaskPixels`/`MaskWidth`/`MaskHeight` always move together, so the
  struct owns the cross-layout formula (`MaskWidthForFaceSize`/`MaskHeightForFaceSize`), the allocate and
  reset pair, and the two predicates the rest of the module checks against: `HasMaskForFaceSize()` before
  writing into the mask and `HasConsistentMask()` before reading out of it. The side that allocates the
  mask and the side that validates it therefore cannot drift apart — a layout change made in only one of
  them would leave validation permanently failing and the mask silently never drawn.
- `FCubeFaceAggregator` — shared 6-face aggregation/debug-mask state, fed by both readback paths below.
  Drives the mask sizing invariant: a submission at a different `FaceSize` re-initializes the per-face
  counts and re-allocates the cross mask rather than reusing buffers laid out for the old size, and
  `FCubeDepthFaceReduction` skips the mask write (counting still runs) if the mask it is handed is not
  the expected `FaceSize*4 x FaceSize*3`. It is also the single entry point into the aggregation path,
  so it owns the face-index contract too: the per-face counts and every orientation table in
  `FCubeDepthFaceReduction` are indexed by `FaceIndex` directly, and a value outside
  `[0, NumCubeFaces)` is rejected rather than written past the end of a fixed-size
  array (`FCubeDepthFaceReduction` repeats the check, since it is public API in its own right). A face
  carrying no texels (`DepthTexels == nullptr`, or a `FaceSize` of zero or less) is rejected the same
  way and for a sharper reason: the counts are assigned unconditionally after the reduction, so letting
  one through would replace that face's "unsampled = open" seed with 0/0 and drop it out of the
  aggregate entirely — biasing the ratio toward whatever the other five faces say instead of reading as
  open. A negative `FaceSize` is worse still, since `FaceSize * FaceSize` squares back into a positive
  texel count and would read `DepthTexels` for a face that has none.
- `FCubeDepthSyncReadback` — blocking single-face readback (used when `bUseAsyncReadback = false`, and by
  the bake system below). It derives the face size from the readback itself, so it `ensure`s the result is
  square before submitting; a non-square readback is skipped rather than read past its end, leaving that
  face at the aggregator's "unsampled = open" default.
- `FCubeDepthAsyncReadback` — non-blocking single-face RHI readback (used when `bUseAsyncReadback = true`).
  It reduces on the render thread, where an over-read is much harder to trace back, so it holds the same
  square-face invariant from both ends: `RequestFaceReadback()` `ensure`s the render target is square
  before taking the request, and the reduce `ensure`s the staging row pitch is at least the face size
  before walking rows (the pitch may be *padded* for GPU alignment, never narrower). A face failing
  either check is skipped rather than read past its end, leaving the aggregator's previous value in
  place, matching `FCubeDepthSyncReadback`.
- `FCubeDepthFaceReduction` — shared per-face depth→open/occluded reduction and debug-mask layout logic.
- `FCubeFaceCaptureRig` (`CubeDepth/CubeFaceCaptureRig.h/.cpp`) — shared static helpers for configuring, attaching,
  and orienting the 6 fixed-direction `USceneCaptureComponent2D` faces, creating their depth render
  targets, and applying the `Occlusion|Blacklist` settings to all 6 at once. Used by both
  `URuntimeOcclusionCheckComponent` and `AOcclusionBakeVolume` so the capture-rig setup logic
  isn't duplicated between the runtime component and the bake volume. Like the rest of the capture path
  it checks what it is handed: a null capture (or attach parent) makes the setters no-ops rather than
  taking the whole call down, and `CreateDepthRenderTarget()` answers a null outer or a resolution of
  zero or less with `nullptr` instead of a degenerate target — which is safe precisely because both
  readback paths skip a face whose target is null, leaving it at the aggregator's "unsampled = open".
- `FOcclusionSmoothing` (`Shared/OcclusionSmoothing.h/.cpp`) — the `OcclusionRatio` smoothing
  (`FInterpTo`) and `EnclosedThreshold`/`OpenThreshold` hysteresis logic, so no component has to
  duplicate it. Every occlusion component runs its raw value through this one step.
- `FOnEnclosureStateChanged` (`Shared/EnclosureStateChanged.h`) — the `BlueprintAssignable` event every
  occlusion component broadcasts when `bIsEnclosed` flips. Kept in a header of its own rather than next
  to `FOcclusionSmoothing`: it is the public contract Blueprints bind to, while the smoothing struct is
  an implementation helper, and a reader looking for the delegate should not have to guess that it
  lives in a file named after the maths.

### Blacklist

`Occlusion|Blacklist` exposes properties to reduce what each face capture has to traverse. Every one of
them is re-applied to all 6 face captures on each capture trigger (`ApplyCaptureBlacklist()` from
`TriggerCapture()`), not once at `BeginPlay`, so a change made at runtime -- from a Blueprint or the
details panel during PIE -- reaches the next capture. Six `HiddenActors` assignments and five show-flag
writes are negligible next to the scene captures the same trigger is about to issue.
`AOcclusionBakeVolume` re-applies its own copy of these between bakes for the same reason.

- **`BlacklistActors`** — actors excluded from every face's depth capture (set as `HiddenActors` on all
  6 `FaceCaptures`).
- **`bHideParticles` / `bHideFoliage` / `bHideSkeletalMeshes` / `bHideTranslucency` / `bHideDecals`** —
  per-category `ShowFlags` toggles applied to all 6 `FaceCaptures`.

### Migrating existing Blueprints

`USyncRuntimeOcclusionComponent` and `UAsyncRuntimeOcclusionComponent` have been removed. Any Blueprint
that referenced one of them (e.g. `BP_ThirdPersonCharacter`) will lose that component reference on load
and must be manually fixed up in the Blueprint editor: add `URuntimeOcclusionCheckComponent` in its place
and reconfigure its exposed properties (`SkyDistance`, `MinCaptureMoveDistance`, the two toggles above,
etc.). This step cannot be automated from source and must be done once per affected Blueprint. The
numeric properties carry `ClampMin`/`ClampMax` ranges, so the details panel rejects values that would
break the component: `CubemapResolution` >= 1 (0 would build a 0x0 face render target), `SampleInterval`
>= 0.01 (a rate of 0 makes `SetTimer` skip the smoothing timer entirely and freeze `OcclusionRatio`),
`SkyDistance` >= 1, `SmoothingSpeed` >= 0, and both hysteresis thresholds inside [0, 1].
Those ranges only bind the details panel, though: every one of these is `BlueprintReadWrite` and can
be written past its `ClampMin` at runtime. `CubemapResolution` and `SkyDistance` are therefore also
clamped where they are used -- `SkyDistance` through `GetEffectiveSkyDistance()`, which every read
goes through because the value is both the captures' culling distance and the readback's open-sky
threshold, and rounding only one of the two would put them back out of step (zero or negative would
otherwise make every depth texel compare as open and report the owner as permanently open with
nothing logged). `AOcclusionBakeVolume` guards its own `SkyDistance` the same way.

`URuntimeOcclusionComponent` was itself renamed to `URuntimeOcclusionCheckComponent`. Any Blueprint that
already had the old-named component added will lose that reference on load as well, and needs the same
manual re-add/reconfigure treatment described above.

## Baked (Static) Occlusion Detection

For occlusion checks around static geometry, the runtime per-frame scene capture in
`URuntimeOcclusionCheckComponent` can be replaced with a one-time editor bake plus a cheap runtime lookup,
using the following three classes:

- **`UOcclusionBakeData`** (`Bake/OcclusionBakeData.h/.cpp`) — a `UDataAsset` holding a baked 3D grid of
  per-cell open-sky fractions (create one from the Content Browser). `SampleOpenFraction(WorldLocation)`
  trilinearly interpolates the grid at runtime, with flat-edge extrapolation outside the baked bounds;
  grid cells never written during a bake default to `1.0` (fully open), matching
  `FCubeFaceAggregator`'s "unsampled = open" convention. The lookup is the whole runtime cost: a
  `TArray<float>` index and an interpolation, touching neither the renderer nor the GPU, so this
  component runs on a rendererless dedicated server as happily as the trace one does. The GPU work is
  real but it is all spent once, in the editor, during the bake.
- **`AOcclusionBakeVolume`** (`Bake/OcclusionBakeVolume.h/.cpp`) — a map-placeable `AVolume` (like
  `APostProcessVolume` or `ALightmassImportanceVolume`): drop it into the level from the Place Actors
  panel and resize its brush to cover the area to bake, no host actor required. The grid bounds are taken
  directly from the volume's own placed brush (`AVolume::GetBounds()`, axis-aligned, rotation ignored) —
  there is no separate extent property. Configure `TargetGridSpacing` to control the uniform 3D sample
  density inside those bounds (the same volume-grid-sampling approach used by GI/Lightmass importance
  volumes), assign a `BakeDataAsset`, then press the `Bake Occlusion` button (`UFUNCTION(CallInEditor)`)
  in the Details panel. At each grid point a non-root `CaptureAnchor` child component (not the volume's
  brush itself) is moved into position and captures a 6-face depth cubemap (reusing `FCubeFaceCaptureRig`
  / `FCubeDepthSyncReadback` / `FCubeFaceAggregator`), writing the resulting open-sky fraction into the
  data asset — the placed volume never moves during a bake, and the anchor is put back where it started
  once the sweep finishes (it is a non-transient component, so leaving it parked at the last grid
  point would bake a stray offset into the saved level). Bakes are capped at 50,000 grid points (each
  point is 6 blocking GPU readbacks) — shrink the volume or increase `TargetGridSpacing` if
  `EstimateSampleCount()` exceeds that. That count is computed in 64-bit and saturates at `MAX_int32`,
  so an oversized volume stays over the cap instead of wrapping under it. The grid arithmetic behind
  both the cap and the sweep -- how many points fit the bounds, how far apart they sit, and how many
  there are in total -- lives in `Bake/OcclusionBakeGrid.h/.cpp` as free functions rather than on the
  volume, so it can be exercised with no world, actor or brush (see the tests below). After baking, save both the level and the `UOcclusionBakeData`
  asset. `bShowDebugGrid` draws the volume bounds (and, for grids up to 5,000 points, the individual
  sample points) live in the editor viewport (no PIE required — the viewport just needs to be in Realtime
  mode). Once `BakeDataAsset` holds *readable* baked data, each sample point is colored by its
  `OpenFraction` via `FColor::MakeRedToGreenColorFromScalar` (green = open, red = occluded) — a cheap
  probe-style preview of the bake result without a separate viewer. Points fall back to a uniform yellow
  when `BakeDataAsset` is unassigned, not yet baked, or baked but unreadable — the preview asks
  `UOcclusionBakeData::IsValidGrid()`, the same gate `SampleOpenFraction()` answers through, so an asset
  whose dimensions and sample array disagree reads as unbaked rather than being painted uniformly green
  by that method's fully-open degradation. If the grid exceeds the 5,000-point debug-draw cap,
  only the bounds box is shown (no points); a `LogOcclusionBake` warning is logged once explaining the
  sample count and suggesting a larger `TargetGridSpacing` to preview points. The capture rig is built once and
  reused across bakes, but `CubemapResolution` (clamped to >= 1) and `SkyDistance` (likewise clamped to
  >= 1, since zero or negative would make every depth texel compare as open and bake the whole volume as
  fully open with nothing logged) are re-checked on every
  bake: editing either re-creates the face render targets / re-applies `MaxViewDistanceOverride` before
  capturing, so a second bake can't run with a stale rig while the readback uses the edited `SkyDistance`
  as its open-sky threshold.
- **`UBakedOcclusionCheckComponent`** (`Components/BakedOcclusionCheckComponent.h/.cpp`) — the runtime counterpart,
  placed on any actor that needs cheap occlusion checks against a bake. It periodically samples an
  assigned `BakeDataAsset` at its own world location and smooths the result into `OcclusionRatio` /
  `bIsEnclosed` / `OnEnclosureStateChanged`, mirroring `URuntimeOcclusionCheckComponent`'s smoothing
  behavior but without any per-frame scene capture cost. If `BakeDataAsset` is unset or not yet baked, it
  reports fully open and warns once -- once per cause, not once in total, because the asset can be
  assigned at runtime and a component that has already reported the missing one still needs to be
  able to report that what it was later given is unbaked. Its `SampleInterval` / `SmoothingSpeed` / `EnclosedThreshold` / `OpenThreshold`
  carry the same `ClampMin`/`ClampMax` ranges as the runtime component's, so the two stay configurable
  the same way.

Baking is editor-only (the module has no `UnrealEd` dependency, so there is no progress dialog — progress
is logged to `LogOcclusionBake`) and does not run in a packaged game; bake ahead of time and ship the
resulting `UOcclusionBakeData` assets. The bake grid is axis-aligned only (no rotation support), the same
simplification GI/Lightmass volumes make.

`AOcclusionBakeVolume` replaces the earlier `UOcclusionBakeVolumeComponent` (a `USceneComponent` that had
to be attached to some host actor). Any level with a `UOcclusionBakeVolumeComponent` already placed will
lose that component on load and needs a `AOcclusionBakeVolume` placed and reconfigured (`TargetGridSpacing`,
`BakeDataAsset`, blacklist settings, brush size in place of the old `BoxExtent`) in its place manually.

## Lightmass Probe Occlusion Detection

A third way to answer the same question, this one reusing what the level's own lighting build already
produced instead of capturing (runtime) or baking (`AOcclusionBakeVolume`) anything of its own. Lightmass
stores, per baked probe, a **sky bent normal** whose vector *length* is the fraction of the sky visible at
that point (baked sky AO), plus a **directional light shadowing** term (`0` = fully shadowed, `1` = the
directional light reaches the point). Both are readable on the CPU at any world position, which is exactly
the signal the other two systems go to considerable trouble to measure.

- **`UProbeOcclusionCheckComponent`** (`Components/ProbeOcclusionCheckComponent.h/.cpp`) — drop it on any actor. It
  samples the baked probe data at its own world location every `SampleInterval` and smooths the result
  into `OcclusionRatio` / `bIsEnclosed` / `OnEnclosureStateChanged` through the shared
  `FOcclusionSmoothing`, so its public surface, property clamps and logging match
  `UBakedOcclusionCheckComponent` exactly. No scene capture, no GPU readback, no bake asset — the cost is
  one trilinear lookup per sample.
  - **`OcclusionMetric`** — `SkyVisibility` (default; `1 - sky bent normal length`, the closest match to
    the scene-capture path's open fraction), `DirectionalLightShadowing` (`1 - shadowing`; sensitive to a
    roof overhead rather than to sky visibility, and needs no Sky Light), or `MaxOcclusion` (the more
    occluded of the two, a conservative indoor reading).
  - **`PreferredSource`** — `Auto` (default) tries the volumetric lightmap first and falls back to sparse
    volume lighting samples; the two explicit values pin one source without fallback. Each attempt
    reads into its own sample and is committed only if it succeeded, so a failed source can never
    leak a half-written reading into the fallback's result — `IOcclusionProbeSource` leaves the
    sample unspecified on failure rather than requiring implementations to keep it pristine.
  - With `bShowDebug`, the on-screen line also reports which source was actually resolved, and the sample
    point is drawn with `DrawDebugPoint` colored by occlusion (green = open, red = occluded).
- **`FVolumetricLightmapProbeSource`** (`Probe/VolumetricLightmapProbeSource.h/.cpp`) — reads the volumetric
  lightmap brick data (`World Settings > Lightmass > Volume Lighting Method = Volumetric Lightmap`, the
  default) through `UMapBuildDataRegistry`, mirroring the engine's own CPU path
  (`InterpolateVolumetricLightmap()` in `Runtime/Renderer/Private/LightMapRendering.cpp`). The sky bent
  normal is decoded the way the shader does it (`GetVolumetricLightmapSkyBentNormal()` in
  `VolumetricLightmapShared.ush`, `xyz * 2 - 1`) rather than the way that CPU path does, which omits the
  bias removal. Each brick layer is discarded independently once uploaded to the GPU, so
  finding a brick is not the same as reading a value out of it: if neither the sky bent normal nor the
  directional shadowing layer is readable, this source reports failure instead of a fully-open sample,
  so `Auto` falls through to the sparse-sample source and a genuinely unreadable bake is logged rather
  than silently reading as open. Every layer is length-checked before it is indexed, through
  `VoxelLayerExtent::HasFullVoxelData()` (`Probe/VoxelLayerExtent.h/.cpp`): `SampleIndirectionTexture()`
  and `FilteredVolumeLookup()` do no bounds checking of their own, so a buffer that does not match its
  layer's dimensions exactly would be read past its end in Shipping. The voxel count is multiplied in
  64-bit so a large brick dimension cannot wrap into a value that accidentally matches a short buffer.
- **`FVolumeLightingSampleProbeSource`** (`Probe/VolumeLightingSampleProbeSource.h/.cpp`) — reads the sparse
  volume lighting sample octree (`Volume Lighting Method = Sparse Volume Lighting Samples`) via
  `ULevel::PrecomputedLightVolume->InterpolateIncidentRadiancePoint()`, normalizing the accumulated
  outputs by the accumulated weight the same way `FIndirectLightingCache` does.
- **`FOcclusionProbeSampler`** (`Probe/OcclusionProbeSampler.h/.cpp`) — owns both sources and resolves which one
  to read, logging only when the resolved source changes. `IOcclusionProbeSource` /
  `FOcclusionProbeSample` (`Probe/OcclusionProbeSource.h`, `Probe/OcclusionProbeSample.h`) are the shared interface and
  result type.

### Requirements and limits

- The level's **lighting must be built**. With `r.AllowStaticLighting=0` (fully dynamic Lumen setups) no
  baked probe data exists at all and the component reports fully open, warning once — and the warning
  says so specifically, rather than sending you to rebuild lighting that was never going to be read.
  **This project ships with `r.AllowStaticLighting=False` in `Config/DefaultEngine.ini`**, so out of
  the box this is the one occlusion component that does nothing here; the scene-capture, self-baked
  grid and trace components all work as-is. Enabling static lighting and building lighting is a
  project-wide rendering decision (it is what the Lumen setup is trading away), so it is left to you.
- `SkyVisibility` needs a **stationary Sky Light** in the level: Lightmass only generates the sky bent
  normal layer when one is present. Without it the component warns once and treats the sample as open;
  switch `OcclusionMetric` to `DirectionalLightShadowing` for levels lit without a Sky Light.
- **Cooked builds**: the volumetric lightmap's CPU copy is discarded after GPU upload (the engine sets
  `bNeedsCPUAccess = GIsEditor`), so that source works in the editor and PIE but not in a packaged desktop
  build. For a shipping build, set `Volume Lighting Method` to `Sparse Volume Lighting Samples` and rebuild
  lighting — that octree stays CPU-resident after cooking.
- **Dedicated servers**: this is the one occlusion component that cannot run on one, and not because of
  the cooked-build note above -- the sparse sample octree does survive cooking. Reading it goes through
  `FPrecomputedLightVolume::IsAddedToScene()`, and the only caller of `AddToScene()` anywhere in the
  engine (`ULevel::InitializeRenderingResources`, `Level.cpp:3752`) sits behind `FApp::CanEverRender()`,
  which returns false for `UE_SERVER`, `IsRunningDedicatedServer()` and `-nullrhi` alike
  (`Core/Public/Misc/App.h:400`). Even reached, `AddToScene()` only marks the volume added when the world
  has an `FScene`, which a rendererless server does not. The trace and self-baked-grid components are the
  two that serve. (The same `-nullrhi` clause means this component also reports fully open under the
  headless automation harness, which is why nothing here tests it.)
- The bent normal's length is a cosine-weighted sky visibility term, not a solid-angle open fraction, so
  `EnclosedThreshold` / `OpenThreshold` may need retuning even though they default to the same values as
  the other two components. Attaching a `URuntimeOcclusionCheckComponent` to the same actor and comparing
  the two `OcclusionRatio` values side by side is the quickest way to calibrate.
- Distance Field AO and Lumen were considered as sources and are not usable here: both live entirely on
  the GPU with no CPU-readable per-point value.

## Trace Occlusion Detection

The fourth system, and the only one that touches neither the renderer nor a lighting build.
`UTraceOcclusionCheckComponent` (`Components/TraceOcclusionCheckComponent.h/.cpp`) fires a sphere of physics line
traces out from its own world location every `SampleInterval` and uses the fraction that were blocked as
the raw occlusion value, smoothed through the same `FOcclusionSmoothing` as the other three. Because it
is pure CPU collision work, it runs on a rendererless dedicated server and costs no GPU time at all --
at runtime *or* offline, which is what sets it apart from the baked grid above rather than the dedicated
server support itself.

- **`NumTraceDirections`** (64 by default) — directions are generated by `FSphereTraceDirections`
  (`Trace/SphereTraceDirections.h/.cpp`) using a Fibonacci / golden-angle sphere, which stays evenly
  distributed at any count instead of bunching samples at the poles the way a lat/long grid would.
- **`TraceDistance`** (20,000 uu) — this component's analogue of the capture path's `SkyDistance`.
- **`bUseAsyncTrace`** (`Occlusion|Performance`, default `true`) — `true`: each sample issues a batch of
  `AsyncLineTraceByChannel(EAsyncTraceType::Test, ...)` and picks the result up on a later sample, so
  nothing blocks the game thread. `false`: blocking `LineTraceTestByChannel` every sample, result
  available immediately. `FTraceOcclusionSampler` (`Trace/TraceOcclusionSampler.h/.cpp`) owns both paths and
  the batch bookkeeping; the async batch state lives in a `TSharedPtr` bound through
  `FTraceDelegate::CreateSP`, so a component destroyed mid-batch simply never gets the callback rather
  than dangling. The counting itself — how many traces were issued, how many came back, how many were
  blocked, and when the batch is therefore done — is `FTraceBatchCounters`
  (`Trace/TraceBatchCounters.h/.cpp`), kept apart from the UE trace types so it can be tested without a
  world. `AsyncLineTraceByChannel` can refuse a trace, so the count committed to it is what was actually
  issued, not what was requested: a batch that issued nothing completes immediately instead of waiting
  on callbacks that will never arrive.
- **`TraceChannel` / `bTraceComplex` / `bIgnoreOwner` / `IgnoredActors`** — the trace-side equivalent of
  the capture path's show-flag and `BlacklistActors` filtering.
- With `bShowDebug`, every traced direction is drawn with `DrawDebugLine` (red = blocked, green = clear)
  alongside the usual on-screen ratio/state line. Coloring re-issues one cheap test trace per direction,
  so debug drawing costs an extra trace pass — paid only while `bShowDebug` is on.

### How it differs from the capture path

| | Scene-depth capture | Trace |
|---|---|---|
| What blocks | anything rendered (no collision needed) | **only collision** |
| Resolution | 6 x 16 x 16 = 1536 directions | `NumTraceDirections` (64 by default) |
| Cost | GPU: 6 scene renders | **CPU only**, no GPU work |
| Dedicated server | no | **yes** |

Non-collidable decorative meshes, foliage, particles and translucent geometry are traced straight
through even when they visually enclose the owner, while an invisible blocking volume reads as full
occlusion. The two components therefore disagree by design; the gap widens the more a level relies on
non-collidable set dressing. `EnclosedThreshold` / `OpenThreshold` default to the same values as the
other three components, but expect to retune them — attaching both components to one actor and comparing
their `bShowDebug` output is the quickest way.

## Tests

Ten automation tests cover the pure logic the components share, all compiled only under
`WITH_DEV_AUTOMATION_TESTS`:

- **`OcclusionCheck.OcclusionSmoothing`** (`Tests/OcclusionSmoothingTest.cpp`) pins the hysteresis contract of
  `FOcclusionSmoothing`, the smoothing step every occlusion component runs through: the band holds the
  previous state from either side, a change is reported exactly once per transition, reversed
  `EnclosedThreshold` / `OpenThreshold` values still behave as hysteresis rather than as a single
  chattering threshold, and the interpolation never overshoots its target.
- **`OcclusionCheck.CubeFaceAggregator`** (`Tests/CubeFaceAggregatorTest.cpp`) covers the depth-texel to
  open-fraction reduction shared by the capture and bake paths: the "unsampled = open" seeding, a
  resubmitted face replacing rather than accumulating, all-six-occluded reading as fully enclosed,
  partial faces contributing texel-wise, a `FaceSize` change rebuilding both the counts and the mask,
  and the debug mask coloring occluded texels red while unused cross corners stay black. Out-of-range face indices (both
  edges of the range and a value far outside it) are checked too: they must leave the aggregate
  untouched, and a valid face submitted afterwards must still apply.
- **`OcclusionCheck.CubeDepthFaceReduction`** (`Tests/CubeDepthFaceReductionTest.cpp`) pins the debug-mask
  half of `FCubeDepthFaceReduction`: the six orientation tables that place each face into the unfolded-cube
  cross. It asserts the structural invariants rather than the table values -- each face fills exactly one
  cross cell (so the flip/rotate chain neither collapses two texels onto one pixel nor escapes the cell),
  no two faces claim the same cell, open/occluded colors agree with the counts, a mask sized for a
  different `FaceSize` is left untouched while counting continues, and `bBuildMask = false` writes nothing.
  A slipped index or sign here fails nothing on its own: the captures still render and the occlusion ratio
  is still right, since it is counted independently of the mask -- only the debug image is quietly wrong.
- **`OcclusionCheck.SphereTraceDirections`** (`Tests/SphereTraceDirectionsTest.cpp`) checks that
  `FSphereTraceDirections` keeps producing an evenly spread set: unit-length vectors, no duplicates,
  coverage reaching both poles, and a near-zero vector sum (an even spread has no net bias, so a set
  collapsed onto one hemisphere fails). The trace path's occlusion ratio is only unbiased while that
  holds.
- **`OcclusionCheck.OcclusionBakeData`** (`Tests/OcclusionBakeDataTest.cpp`) pins the grid contract of
  `UOcclusionBakeData`, which `AOcclusionBakeVolume` writes and `UBakedOcclusionCheckComponent` reads:
  an unbaked asset reading fully open, `BeginBake()` refusing a grid whose point count overflows the
  flattened `int32` index (and `IsValidGrid()` still failing it after `EndBake()`, which is the signal
  `BakeOcclusion()` checks), `WriteSample()` validating each axis *before* flattening so an
  out-of-range coordinate can't land on a valid index belonging to a different cell, and
  `SampleOpenFraction()` interpolating trilinearly, clamping outside the bounds instead of reading past
  the array, and skipping the divide for a zero `CellSize`.
- **`OcclusionCheck.CubeFaceCaptureRig`** (`Tests/CubeFaceCaptureRigTest.cpp`) pins the fixed face orientations
  the whole capture path is written against: each face looking along its own signed axis in the
  documented `ECubeFace` order, each signed axis claimed by exactly one face (counted per axis, since a
  total only says the matches add up to six -- which a doubled axis satisfies as well as the correct
  table does), forward and up being
  unit length and perpendicular (`FRotationMatrix::MakeFromXZ` orthogonalizes a leaning up silently, so
  a broken table still builds a plausible rotation), and `GetFaceRotation()` actually carrying local +X
  and +Z onto that forward and up while staying orthonormal. A sign or index slip here does not fail
  anything — the captures still render and the ratio still looks reasonable, it is just measured in the
  wrong direction — which is exactly why it is worth pinning. It also covers the render-target factory:
  a null outer or a non-positive resolution must produce `nullptr`, and a valid request must still come
  back as a square target at the requested size, so the guard rejects only what it is meant to.
- **`OcclusionCheck.OcclusionBakeGrid`** (`Tests/OcclusionBakeGridTest.cpp`) pins the grid arithmetic in
  `OcclusionBakeGrid`: the point count saturating at `MAX_int32` instead of wrapping, `ComputeDimensions()`
  clamping before the cast (so a huge volume with a small spacing never reaches an out-of-range
  `FMath::RoundToInt`), every axis holding at least one point, the non-positive spacing fallback, and the
  cell size dividing `2 * Extent` exactly so the grid spans the bounds. The saturation is the part worth
  pinning: broken, the build still succeeds and small volumes still bake correctly, while a large one
  wraps to a *negative* count that slips under the 50,000-point cap and starts a bake that never finishes.
- **`OcclusionCheck.SharedOcclusionProperties`** (`Tests/SharedOcclusionPropertiesTest.cpp`) pins the seven
  properties all four components declare *independently* rather than share -- `SampleInterval`,
  `SmoothingSpeed`, `EnclosedThreshold`, `OpenThreshold`, `bShowDebug`, `OcclusionRatio`, `bIsEnclosed` --
  checking through reflection that their type, exposure flags, `ClampMin`/`ClampMax`/`Category` metadata and
  CDO defaults still agree across the four. Editing one component's clamp or default compiles cleanly and
  warns about nothing, while two of the class comments promise the reader that these defaults match the
  other components. The test hardcodes none of the values: it compares the other three against
  `URuntimeOcclusionCheckComponent`, so retuning all four together still passes and only a lone outlier
  fails. Unifying the duplication itself is a separate design decision, still open in `TODO.md`.
- **`OcclusionCheck.TraceBatchCounters`** (`Tests/TraceBatchCountersTest.cpp`) pins the async trace batch's
  counting and completion rule: a batch completes only once every *issued* trace has come back, a batch
  that issued nothing completes immediately, and the blocked fraction divides by the issued count and
  reports 0 (fully open) when nothing was issued. The case worth pinning is the empty batch. Seeding the
  count from the requested number of directions instead works perfectly whenever every trace queues, and
  only misbehaves when one does not -- and then `IsBatchInFlight()` never clears again, so the component
  freezes on its last value with nothing logged and a build that still succeeds.
- **`OcclusionCheck.VoxelLayerExtent`** (`Tests/VoxelLayerExtentTest.cpp`) pins the length check standing
  between the volumetric lightmap's CPU buffers and two engine lookups that do no bounds checking:
  the voxel count multiplied in 64-bit (so a large brick dimension cannot wrap), and the buffer length
  required to match *exactly* rather than merely being large enough, since a layer discarded after its
  GPU upload must not be satisfied by another layer's buffer. Either relaxation still reads correctly on
  an ordinary built level and only goes out of bounds on the levels nobody tests with.

Run them headless with:

```
UnrealEditor-Cmd.exe <path>\OcclusionCheck.uproject -ExecCmds="Automation RunTests OcclusionCheck; Quit" -unattended -nopause -nullrhi
```

or from the editor's Session Frontend under `OcclusionCheck`. Note that the editor must be closed first:
it holds `UnrealEditor-OcclusionCheck.dll` open, so a build cannot relink while it runs.

The headless run prints no results to stdout — that only carries UBT's SDK validation. The outcome is
written to `Saved/Logs/OcclusionCheck.log`; `LogAutomationController` lines report each test as
`Test Completed. Result={Success}` or `{Fail}` (a failure names the assertion and its source line), and
the run ends with `**** TEST COMPLETE. EXIT CODE: 0 ****`.
