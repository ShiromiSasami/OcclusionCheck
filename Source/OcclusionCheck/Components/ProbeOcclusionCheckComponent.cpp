// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#include "Components/ProbeOcclusionCheckComponent.h"
#include "Engine/World.h"
#include "DrawDebugHelpers.h"
#include "RenderUtils.h"

DEFINE_LOG_CATEGORY(LogProbeOcclusion);

void UProbeOcclusionCheckComponent::BeginPlay()
{
	Super::BeginPlay();

	StartSampling();
}

void UProbeOcclusionCheckComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	StopSampling();

	Super::EndPlay(EndPlayReason);
}

float UProbeOcclusionCheckComponent::SampleRawOcclusion()
{
	FOcclusionProbeSample ProbeSample;
	if (ProbeSampler.Sample(*GetWorld(), GetComponentLocation(), PreferredSource, ProbeSample))
	{
		if (ProbeSample.bSkyVisibilityAvailable)
		{
			ResolvedMetric = EProbeOcclusionMetric::SkyVisibility;
			return 1.0f - ProbeSample.SkyVisibility;
		}
		if (ProbeSample.bDirectionalShadowingAvailable)
		{
			ResolvedMetric = EProbeOcclusionMetric::DirectionalLightShadowing;
			return 1.0f - ProbeSample.DirectionalLightShadowing;
		}
	}

	ResolvedMetric = EProbeOcclusionMetric::None;

	if (!bHasLoggedMissingDataWarning)
	{
		if (!IsStaticLightingAllowed())
		{
			UE_LOG(LogProbeOcclusion, Warning, TEXT("Static lighting is disabled for this project (r.AllowStaticLighting=0), so Lightmass bakes no probe data at all and %s will always report fully open. This is the one occlusion component that needs static lighting; the scene-capture, self-baked-grid and trace components all work without it."), *GetPathName());
		}
		else
		{
			UE_LOG(LogProbeOcclusion, Warning, TEXT("No baked probe data readable at %s; reporting fully open. Check that lighting has been built, that the level has a stationary Sky Light to provide sky visibility, and that cooked builds set World Settings > Lightmass > Volume Lighting Method to Sparse Volume Lighting Samples if that is the source you need."), *GetPathName());
		}
		bHasLoggedMissingDataWarning = true;
	}

	return 0.0f;
}

FString UProbeOcclusionCheckComponent::GetDebugDetail() const
{
	return FString::Printf(TEXT("  Source=%s Metric=%s"), LexToString(ProbeSampler.GetResolvedSourceType()),
		*UEnum::GetValueAsString(ResolvedMetric));
}

void UProbeOcclusionCheckComponent::DrawMethodDebug() const
{
	const FVector Location = GetComponentLocation();
	const float Duration = SampleInterval * 1.5f;
	const FColor Color = FColor::MakeRedToGreenColorFromScalar(1.0f - OcclusionRatio);

	// 球は取得位置の目印であり、測定範囲を表すものではない。
	DrawDebugSphere(GetWorld(), Location, 15.0f, 12, Color, false, Duration, 0, 1.5f);
	const FString Label = FString::Printf(TEXT("OcclusionRatio=%.2f%s"), OcclusionRatio, *GetDebugDetail());
	DrawDebugString(GetWorld(), Location + FVector(0.0f, 0.0f, 25.0f), Label, nullptr, Color, Duration);
}
