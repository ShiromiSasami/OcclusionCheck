// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "Shared/EnclosureStateChanged.h"
#include "Shared/OcclusionSmoothing.h"
#include "BakedOcclusionCheckComponent.generated.h"

DECLARE_LOG_CATEGORY_EXTERN(LogBakedOcclusion, Log, All);

/**
 * Runtime counterpart to AOcclusionBakeVolume: periodically samples a pre-baked
 * UOcclusionBakeData grid at this component's world location and smooths the result into
 * OcclusionRatio / bIsEnclosed, the same way URuntimeOcclusionCheckComponent does for its live
 * per-frame scene captures -- but at a fraction of the runtime cost, since sampling a baked grid is a
 * cheap trilinear lookup instead of a scene capture + GPU readback.
 *
 * If BakeDataAsset is unset or not yet baked, this component reports fully open (OcclusionRatio trends
 * to 0.0, bIsEnclosed stays/becomes false).
 */
UCLASS(ClassGroup=(Occlusion), meta=(BlueprintSpawnableComponent))
class OCCLUSIONCHECK_API UBakedOcclusionCheckComponent : public USceneComponent
{
	GENERATED_BODY()

public:
	UBakedOcclusionCheckComponent();

	/** Baked grid this component samples at its own location. Produced by AOcclusionBakeVolume; without it the component reports fully open. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion")
	TObjectPtr<class UOcclusionBakeData> BakeDataAsset;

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
	/** Samples BakeDataAsset at the current location, then interpolates OcclusionRatio and evaluates hysteresis. */
	void UpdateSmoothing();

	FTimerHandle SampleTimerHandle;

	// One latch per condition, not one for both: BakeDataAsset is EditAnywhere/BlueprintReadWrite and
	// can be swapped at runtime, so a component that starts with no asset and is later given an
	// unbaked one has to be able to report the second problem after having reported the first.
	// Sharing a latch would leave the user looking at a message about the wrong cause.
	// UProbeOcclusionCheckComponent splits its two warnings the same way.
	bool bHasLoggedMissingAssetWarning = false;

	bool bHasLoggedUnbakedAssetWarning = false;
};
