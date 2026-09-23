// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "Engine/EngineTypes.h"
#include "Shared/EnclosureStateChanged.h"
#include "Shared/OcclusionSmoothing.h"
#include "Trace/TraceOcclusionSampler.h"
#include "TraceOcclusionCheckComponent.generated.h"

DECLARE_LOG_CATEGORY_EXTERN(LogTraceOcclusion, Log, All);

/**
 * Fourth way of deciding whether the owner is "enclosed" (indoors), alongside
 * URuntimeOcclusionCheckComponent (live scene-depth capture), UBakedOcclusionCheckComponent
 * (self-baked grid) and UProbeOcclusionCheckComponent (Lightmass-baked probes): this one fires a
 * sphere of physics line traces from the owner's location and uses the blocked-trace fraction as the
 * raw occlusion value. Because it never touches the renderer -- no scene capture, no GPU readback, no
 * lighting build -- it is the only one of the four that needs no GPU at any stage, offline included.
 *
 * That is not the same as being the only one that runs on a rendererless dedicated server:
 * UBakedOcclusionCheckComponent's runtime path is a trilinear lookup into a TArray<float> on a
 * UDataAsset and touches the renderer just as little, it simply pays its GPU cost once in the editor
 * bake instead. UProbeOcclusionCheckComponent is the one that genuinely cannot: reading the sparse
 * sample octree needs FPrecomputedLightVolume::IsAddedToScene(), and the sole caller of AddToScene()
 * (ULevel::InitializeRenderingResources) sits behind FApp::CanEverRender(), which is false on a
 * dedicated server -- and AddToScene() only marks the volume added when the world has an FScene at all.
 * What is distinctive here is the absence of any offline step: no bake asset to keep in sync, no
 * lighting build to rebuild.
 *
 * The tradeoff is what it actually measures: only things with collision block a trace. Non-collidable
 * decorative meshes, foliage, particles and translucent geometry are traced straight through even
 * though they may visually enclose the owner, while an invisible blocking volume counts as full
 * occlusion. It is therefore normal and expected for this component's OcclusionRatio to disagree with
 * the scene-capture path's for the same location.
 *
 * Direction resolution is also capped at NumTraceDirections (64 by default) versus the scene-capture
 * path's 6x16x16 = 1536 depth texels, so this component can miss narrow openings that the capture path
 * would catch.
 *
 * EnclosedThreshold / OpenThreshold default to the same values as the other three components for
 * consistency, but given the differences above they may need retuning for a given level.
 */
UCLASS(ClassGroup=(Occlusion), meta=(BlueprintSpawnableComponent))
class OCCLUSIONCHECK_API UTraceOcclusionCheckComponent : public USceneComponent
{
	GENERATED_BODY()

public:
	UTraceOcclusionCheckComponent();

	/** Number of directions traced over the sphere each sample. Higher is a more accurate but more expensive estimate. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion", meta=(ClampMin="4", UIMin="8", UIMax="256"))
	int32 NumTraceDirections = 64;

	/** Length in uu of each trace; also this component's analogue of the capture path's SkyDistance. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion", meta=(ClampMin="1.0"))
	float TraceDistance = 20000.0f;

	/** Collision channel each trace is issued on. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion")
	TEnumAsByte<ECollisionChannel> TraceChannel = ECC_Visibility;

	/** Trace against complex collision (per-poly) instead of simple collision. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion")
	bool bTraceComplex = false;

	/** Period of the sampling/smoothing timer. Must stay above zero: SetTimer treats a rate of 0 as "no timer", which would freeze OcclusionRatio. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion", meta=(ClampMin="0.01"))
	float SampleInterval = 0.2f;

	/** FInterpTo speed toward the sampled occlusion value. 0 snaps instantly. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion", meta=(ClampMin="0.0"))
	float SmoothingSpeed = 3.0f;

	/** OcclusionRatio at or above which the owner counts as enclosed (hysteresis upper edge). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion", meta=(ClampMin="0.0", ClampMax="1.0"))
	float EnclosedThreshold = 0.7f;

	/** OcclusionRatio at or below which the owner counts as open again (hysteresis lower edge). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion", meta=(ClampMin="0.0", ClampMax="1.0"))
	float OpenThreshold = 0.3f;

	/** Excludes the owning actor from every trace. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion|Blacklist")
	bool bIgnoreOwner = true;

	/** Additional actors excluded from every trace. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion|Blacklist")
	TArray<TObjectPtr<AActor>> IgnoredActors;

	/** True: non-blocking async trace batches. False: blocking sync traces every sample. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion|Performance")
	bool bUseAsyncTrace = true;

	/** Draws the live occlusion ratio/state on screen each sample. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion|Debug")
	bool bShowDebug = false;

	/** Smoothed occlusion in [0, 1]: 0 is fully open sky, 1 is fully enclosed. Updated every SampleInterval. */
	UPROPERTY(BlueprintReadOnly, Category="Occlusion")
	float OcclusionRatio = 0.0f;

	/** OcclusionRatio resolved to a state through the EnclosedThreshold / OpenThreshold hysteresis band. */
	UPROPERTY(BlueprintReadOnly, Category="Occlusion")
	bool bIsEnclosed = false;

	/** Broadcast only when bIsEnclosed flips, not on every sample. */
	UPROPERTY(BlueprintAssignable, Category="Occlusion")
	FOnEnclosureStateChanged OnEnclosureStateChanged;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	/** Samples the trace sphere at the current location, then interpolates OcclusionRatio and evaluates hysteresis. */
	void UpdateSmoothing();

	/** Regenerates CachedDirections if NumTraceDirections has changed since the last sample. */
	void EnsureDirections();

	/** Builds the FCollisionQueryParams shared by the sync and async trace paths (owner/blacklist ignores, trace-complex flag). */
	FCollisionQueryParams MakeQueryParams() const;

	/**
	 * Draws each cached trace direction as a debug line, gated by bShowDebug. Colors the lines by
	 * re-issuing a cheap LineTraceTestByChannel per direction rather than reusing the sampler's result,
	 * since the sampler only returns an aggregate ratio; this means bShowDebug adds an extra trace pass
	 * on top of the sampler's own, so it is only paid while debugging.
	 */
	void DrawDebugTraces() const;

	FTraceOcclusionSampler TraceSampler;

	TArray<FVector> CachedDirections;

	FTimerHandle SampleTimerHandle;

	/** Last raw occlusion value produced by the sampler; held across async samples where a batch may still be in flight. */
	float LastRawOcclusion = 0.0f;
};
