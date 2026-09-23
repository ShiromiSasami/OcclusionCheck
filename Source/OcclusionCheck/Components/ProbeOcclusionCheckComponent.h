// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "Shared/EnclosureStateChanged.h"
#include "Shared/OcclusionSmoothing.h"
#include "Probe/OcclusionProbeSample.h"
#include "Probe/OcclusionProbeSampler.h"
#include "ProbeOcclusionCheckComponent.generated.h"

DECLARE_LOG_CATEGORY_EXTERN(LogProbeOcclusion, Log, All);

/** Which Lightmass-baked quantity to derive the occlusion ratio from. */
UENUM(BlueprintType)
enum class EProbeOcclusionMetric : uint8
{
	/** 1 - sky visibility (sky bent normal length). Closest in meaning to the scene-capture path's "open fraction". Requires a stationary Sky Light in the level. */
	SkyVisibility,
	/** 1 - directional light shadowing. Sensitive to whether there is a roof overhead rather than to sky visibility; no Sky Light required. */
	DirectionalLightShadowing,
	/** The more occluded of the two metrics above, i.e. a conservative reading. */
	MaxOcclusion
};

/**
 * Runtime counterpart to URuntimeOcclusionCheckComponent (live scene capture) and
 * UBakedOcclusionCheckComponent (self-baked grid): a third way of deciding whether the owner is
 * "enclosed" (indoors), this time by reading probe values that Lightmass itself already baked into the
 * level's lighting build (the sky bent normal it stores per-probe for baked sky AO, and/or baked
 * directional light shadowing). Unlike the other two, this component needs neither a runtime scene
 * capture nor a self-authored bake pass -- it just samples whatever the level's own lighting build
 * produced -- but it therefore depends on that lighting build existing and being up to date.
 *
 * The values read here are not a strict match for the scene-capture path's "open fraction": the sky
 * bent normal's length is a cosine-weighted sky visibility term, not a solid-angle open fraction, so
 * EnclosedThreshold / OpenThreshold may need retuning even though they default to the same values as
 * the other components.
 *
 * No baked probe data exists at all when the level is lit with fully dynamic Lumen GI and static
 * lighting disabled (r.AllowStaticLighting=0); in that configuration this component always reports
 * fully open.
 */
UCLASS(ClassGroup=(Occlusion), meta=(BlueprintSpawnableComponent))
class OCCLUSIONCHECK_API UProbeOcclusionCheckComponent : public USceneComponent
{
	GENERATED_BODY()

public:
	UProbeOcclusionCheckComponent();

	/** Which baked quantity (or combination) to derive occlusion from. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion")
	EProbeOcclusionMetric OcclusionMetric = EProbeOcclusionMetric::SkyVisibility;

	/** Which baked probe container to sample; Auto picks whichever the level's lighting build actually filled. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion")
	EOcclusionProbeSourceType PreferredSource = EOcclusionProbeSourceType::Auto;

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
	/** Samples the baked probe data at the current location, then interpolates OcclusionRatio and evaluates hysteresis. */
	void UpdateSmoothing();

	/** Derives the raw (unsmoothed) occlusion value from a probe sample according to OcclusionMetric. */
	float ComputeRawOcclusion(const FOcclusionProbeSample& Sample) const;

	FOcclusionProbeSampler ProbeSampler;

	FTimerHandle SampleTimerHandle;

	bool bHasLoggedMissingDataWarning = false;

	bool bHasLoggedMissingSkyVisibilityWarning = false;
};
