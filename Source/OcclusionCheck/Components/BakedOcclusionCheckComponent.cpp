// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#include "Components/BakedOcclusionCheckComponent.h"
#include "Bake/OcclusionBakeData.h"

DEFINE_LOG_CATEGORY(LogBakedOcclusion);

void UBakedOcclusionCheckComponent::BeginPlay()
{
	Super::BeginPlay();

	StartSampling();
}

void UBakedOcclusionCheckComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	StopSampling();

	Super::EndPlay(EndPlayReason);
}

float UBakedOcclusionCheckComponent::SampleRawOcclusion()
{
	if (BakeDataAsset == nullptr)
	{
		if (!bHasLoggedMissingAssetWarning)
		{
			UE_LOG(LogBakedOcclusion, Warning, TEXT("BakeDataAsset is not set on %s; reporting fully open."), *GetPathName());
			bHasLoggedMissingAssetWarning = true;
		}
		return 0.0f;
	}

	if (!BakeDataAsset->IsValidGrid())
	{
		if (!bHasLoggedUnbakedAssetWarning)
		{
			UE_LOG(LogBakedOcclusion, Warning, TEXT("BakeDataAsset on %s has not been baked yet; reporting fully open."), *GetPathName());
			bHasLoggedUnbakedAssetWarning = true;
		}
		return 0.0f;
	}

	return 1.0f - BakeDataAsset->SampleOpenFraction(GetComponentLocation());
}
