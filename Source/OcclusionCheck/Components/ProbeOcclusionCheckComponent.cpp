// Copyright Epic Games, Inc. All Rights Reserved.

#include "Components/ProbeOcclusionCheckComponent.h"
#include "TimerManager.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "DrawDebugHelpers.h"
#include "RenderUtils.h"

DEFINE_LOG_CATEGORY(LogProbeOcclusion);

UProbeOcclusionCheckComponent::UProbeOcclusionCheckComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UProbeOcclusionCheckComponent::BeginPlay()
{
	Super::BeginPlay();

	UpdateSmoothing();

	GetWorld()->GetTimerManager().SetTimer(SampleTimerHandle, this, &UProbeOcclusionCheckComponent::UpdateSmoothing, SampleInterval, true);
}

void UProbeOcclusionCheckComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorld()->GetTimerManager().ClearTimer(SampleTimerHandle);

	Super::EndPlay(EndPlayReason);
}

float UProbeOcclusionCheckComponent::ComputeRawOcclusion(const FOcclusionProbeSample& Sample) const
{
	const float SkyOcclusion = Sample.bHasSkyVisibility ? (1.0f - Sample.SkyVisibility) : 0.0f;
	const float DirectionalOcclusion = 1.0f - Sample.DirectionalLightShadowing;

	switch (OcclusionMetric)
	{
	case EProbeOcclusionMetric::SkyVisibility:
		return SkyOcclusion;
	case EProbeOcclusionMetric::DirectionalLightShadowing:
		return DirectionalOcclusion;
	case EProbeOcclusionMetric::MaxOcclusion:
	default:
		return FMath::Max(SkyOcclusion, DirectionalOcclusion);
	}
}

void UProbeOcclusionCheckComponent::UpdateSmoothing()
{
	float RawOcclusion;

	FOcclusionProbeSample ProbeSample;
	const bool bSampled = ProbeSampler.Sample(*GetWorld(), GetComponentLocation(), PreferredSource, ProbeSample);

	if (!bSampled)
	{
		RawOcclusion = 0.0f;

		if (!bHasLoggedMissingDataWarning)
		{
			// Both probe sources return immediately when static lighting is off, so none of the usual
			// remedies below apply: there is no bake to fix, and no Volume Lighting Method to switch to.
			// Saying so outright keeps this from sending someone to rebuild lighting that was never going
			// to be read. One latch covers both messages because r.AllowStaticLighting is a startup
			// setting -- a component cannot see one cause and then the other.
			if (!IsStaticLightingAllowed())
			{
				UE_LOG(LogProbeOcclusion, Warning, TEXT("Static lighting is disabled for this project (r.AllowStaticLighting=0), so Lightmass bakes no probe data at all and %s will always report fully open. This is the one occlusion component that needs static lighting; the scene-capture, self-baked-grid and trace components all work without it."), *GetPathName());
			}
			else
			{
				UE_LOG(LogProbeOcclusion, Warning, TEXT("No baked probe data readable at %s; reporting fully open. Check that lighting has been built, that the level has a stationary Sky Light if OcclusionMetric is SkyVisibility, and that cooked builds set World Settings > Lightmass > Volume Lighting Method to Sparse Volume Lighting Samples if that is the source you need."), *GetPathName());
			}
			bHasLoggedMissingDataWarning = true;
		}
	}
	else
	{
		RawOcclusion = ComputeRawOcclusion(ProbeSample);

		if (!ProbeSample.bHasSkyVisibility && OcclusionMetric == EProbeOcclusionMetric::SkyVisibility && !bHasLoggedMissingSkyVisibilityWarning)
		{
			UE_LOG(LogProbeOcclusion, Warning, TEXT("Baked probe data at %s has no sky bent normal layer (no stationary Sky Light in the level?); OcclusionMetric is SkyVisibility so this sample is treated as fully open."), *GetPathName());
			bHasLoggedMissingSkyVisibilityWarning = true;
		}
	}

	const bool bEnclosureChanged = FOcclusionSmoothing::UpdateRatioAndEnclosure(RawOcclusion, SampleInterval, SmoothingSpeed, EnclosedThreshold, OpenThreshold, OcclusionRatio, bIsEnclosed);

	// Both values are read after the update so the pair is a consistent snapshot, matching
	// URuntimeOcclusionCheckComponent::UpdateSmoothing().
	UE_LOG(LogProbeOcclusion, Verbose, TEXT("OcclusionRatio=%.2f bIsEnclosed=%d"), OcclusionRatio, bIsEnclosed);

	if (bEnclosureChanged)
	{
		UE_LOG(LogProbeOcclusion, Log, TEXT("Enclosure state changed: %s"), bIsEnclosed ? TEXT("Enclosed") : TEXT("Open"));
		OnEnclosureStateChanged.Broadcast(bIsEnclosed);
	}

	if (bShowDebug && GEngine)
	{
		GEngine->AddOnScreenDebugMessage(reinterpret_cast<uint64>(this), SampleInterval * 1.5f, FColor::Cyan,
			FString::Printf(TEXT("OcclusionRatio=%.2f  %s  Source=%s"), OcclusionRatio, bIsEnclosed ? TEXT("ENCLOSED") : TEXT("OPEN"), LexToString(ProbeSampler.GetResolvedSourceType())));

		DrawDebugPoint(GetWorld(), GetComponentLocation(), 12.0f, FColor::MakeRedToGreenColorFromScalar(1.0f - OcclusionRatio), false, SampleInterval * 1.5f);
	}
}
