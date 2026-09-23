// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Volume.h"
#include "CubeDepth/CubeOcclusionSample.h"
#include "OcclusionBakeVolume.generated.h"

class USceneCaptureComponent2D;
class UTextureRenderTarget2D;
class UOcclusionBakeData;

DECLARE_LOG_CATEGORY_EXTERN(LogOcclusionBake, Log, All);

/**
 * Map-placeable volume: bakes a 3D grid of open-sky-fraction samples into a UOcclusionBakeData, walking
 * this volume's own placed brush bounds (axis-aligned, rotation ignored) and capturing a 6-face depth
 * cubemap at each grid point, reusing FCubeFaceCaptureRig / FCubeDepthSyncReadback / FCubeFaceAggregator
 * the same way URuntimeOcclusionCheckComponent does. Behaves like GI/Lightmass importance volumes: drop
 * it into the level, resize the brush, assign a BakeDataAsset, and press Bake Occlusion.
 */
UCLASS(hidecategories=(Collision, Brush, Attachment, Physics, Volume))
class OCCLUSIONCHECK_API AOcclusionBakeVolume : public AVolume
{
	GENERATED_BODY()

public:
	AOcclusionBakeVolume();

	/** Target spacing in uu between sample points. The actual cell size is derived from it so the grid spans the volume bounds exactly. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion|Bake|Grid", meta=(ClampMin="10.0"))
	float TargetGridSpacing = 200.0f;

	/** Per-face resolution of the depth cubemap captured at every grid point. Six faces are rendered per point. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion|Bake", meta=(ClampMin="1"))
	int32 CubemapResolution = 16;

	/** Distance in uu at or beyond which a depth texel counts as open sky; also the captures' culling distance. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion|Bake", meta=(ClampMin="1.0"))
	float SkyDistance = 20000.0f;

	/** Actors hidden from every face capture, so they do not count as occluders in the bake. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion|Blacklist")
	TArray<TObjectPtr<AActor>> BlacklistActors;

	/** Excludes particles from the bake captures. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion|Blacklist")
	bool bHideParticles = false;

	/** Excludes instanced foliage from the bake captures. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion|Blacklist")
	bool bHideFoliage = false;

	/** Excludes skeletal meshes from the bake captures -- they move, so baking them in is usually wrong. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion|Blacklist")
	bool bHideSkeletalMeshes = false;

	/** Excludes translucent geometry from the bake captures. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion|Blacklist")
	bool bHideTranslucency = false;

	/** Excludes decals from the bake captures. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion|Blacklist")
	bool bHideDecals = false;

	/** Data asset the bake writes its grid into. Create one from the Content Browser and save it after baking. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion|Bake")
	TObjectPtr<UOcclusionBakeData> BakeDataAsset;

	/** Draws the volume bounds, and the individual sample points for small enough grids, live in the editor viewport. */
	UPROPERTY(EditAnywhere, Category="Occlusion|Debug")
	bool bShowDebugGrid = false;

	/** Bakes the grid inside this volume's current brush bounds into BakeDataAsset. */
	UFUNCTION(CallInEditor, Category="Occlusion|Bake")
	void BakeOcclusion();

	/** Returns Dimensions.X * Dimensions.Y * Dimensions.Z for the current brush bounds/TargetGridSpacing, for previewing bake cost before running BakeOcclusion. */
	UFUNCTION(CallInEditor, Category="Occlusion|Bake")
	int32 EstimateSampleCount() const;

protected:
	virtual void Tick(float DeltaTime) override;
	virtual bool ShouldTickIfViewportsOnly() const override;

private:
	/**
	 * SkyDistance guarded against the values ClampMin cannot stop, since the property is
	 * BlueprintReadWrite and can be written from anywhere. Zero or negative would make every depth texel
	 * compare as open (FCubeDepthFaceReduction tests Depth >= SkyDistance) and bake the whole volume as
	 * fully open with nothing logged. Read through this everywhere rather than from the property
	 * directly: SkyDistance feeds both the captures' culling distance and the readback's open-sky
	 * threshold, and guarding only one of the two would leave the culling distance below the threshold,
	 * baking the geometry in the gap as open.
	 */
	float GetEffectiveSkyDistance() const;

	/**
	 * Creates 6 face captures + render targets attached to CaptureAnchor (idempotent), and re-applies the
	 * current blacklist. On an already-built rig, also re-applies CubemapResolution / SkyDistance if either
	 * was edited since the rig was built, so a second bake never runs with a stale render target size or
	 * far-clip distance while BakeOcclusion feeds the edited SkyDistance to the readback threshold.
	 */
	void EnsureCaptureRig();

	// Non-root child of RootComponent (the volume's BrushComponent): repositioned per grid point during a
	// bake so the placed volume/brush itself never moves.
	UPROPERTY()
	TObjectPtr<USceneComponent> CaptureAnchor;

	// Sized by a literal rather than NumCubeFaces because UHT parses the length of a reflected fixed-size
	// array itself and does not resolve constants from other headers. The two must stay equal; the
	// FCubeFaceCaptureRig helpers these are passed to take a reference to a NumCubeFaces array, so a
	// mismatch is a compile error rather than something that reaches runtime.
	UPROPERTY()
	TObjectPtr<USceneCaptureComponent2D> FaceCaptures[NumCubeFaces];

	/** Depth targets the six face captures render into, re-created when CubemapResolution changes. */
	UPROPERTY(Transient)
	TObjectPtr<UTextureRenderTarget2D> FaceRenderTargets[NumCubeFaces];

	bool bCaptureRigReady = false;

	// Resolution and sky distance the current rig was actually built with, compared against the editable
	// properties on every EnsureCaptureRig() so edits between bakes take effect.
	int32 CachedRigResolution = 0;
	float CachedRigSkyDistance = 0.0f;

	// Last sample count that triggered the "debug grid exceeds the draw-point cap" warning, so the
	// warning is logged once per distinct over-cap count instead of every Tick while capped.
	int32 LastLoggedOverCapSampleCount = 0;
};
