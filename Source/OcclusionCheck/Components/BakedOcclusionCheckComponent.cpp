// Copyright Epic Games, Inc. All Rights Reserved.

#include "Components/BakedOcclusionCheckComponent.h"
#include "Bake/OcclusionBakeData.h"
#include "TimerManager.h"
#include "Engine/World.h"
#include "Engine/Engine.h"

DEFINE_LOG_CATEGORY(LogBakedOcclusion);

UBakedOcclusionCheckComponent::UBakedOcclusionCheckComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UBakedOcclusionCheckComponent::BeginPlay()
{
	Super::BeginPlay();

	UpdateSmoothing();

	GetWorld()->GetTimerManager().SetTimer(SampleTimerHandle, this, &UBakedOcclusionCheckComponent::UpdateSmoothing, SampleInterval, true);
}

void UBakedOcclusionCheckComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorld()->GetTimerManager().ClearTimer(SampleTimerHandle);

	Super::EndPlay(EndPlayReason);
}

void UBakedOcclusionCheckComponent::UpdateSmoothing()
{
	float RawOcclusion;

	if (BakeDataAsset == nullptr)
	{
		RawOcclusion = 0.0f;

		if (!bHasLoggedMissingAssetWarning)
		{
			UE_LOG(LogBakedOcclusion, Warning, TEXT("BakeDataAsset is not set on %s; reporting fully open."), *GetPathName());
			bHasLoggedMissingAssetWarning = true;
		}
	}
	else if (!BakeDataAsset->IsValidGrid())
	{
		RawOcclusion = 0.0f;

		if (!bHasLoggedUnbakedAssetWarning)
		{
			UE_LOG(LogBakedOcclusion, Warning, TEXT("BakeDataAsset on %s has not been baked yet; reporting fully open."), *GetPathName());
			bHasLoggedUnbakedAssetWarning = true;
		}
	}
	else
	{
		RawOcclusion = 1.0f - BakeDataAsset->SampleOpenFraction(GetComponentLocation());
	}

	const bool bEnclosureChanged = FOcclusionSmoothing::UpdateRatioAndEnclosure(RawOcclusion, SampleInterval, SmoothingSpeed, EnclosedThreshold, OpenThreshold, OcclusionRatio, bIsEnclosed);

	// Both values are read after the update so the pair is a consistent snapshot, matching
	// URuntimeOcclusionCheckComponent::UpdateSmoothing().
	UE_LOG(LogBakedOcclusion, Verbose, TEXT("OcclusionRatio=%.2f bIsEnclosed=%d"), OcclusionRatio, bIsEnclosed);

	if (bEnclosureChanged)
	{
		UE_LOG(LogBakedOcclusion, Log, TEXT("Enclosure state changed: %s"), bIsEnclosed ? TEXT("Enclosed") : TEXT("Open"));
		OnEnclosureStateChanged.Broadcast(bIsEnclosed);
	}

	if (bShowDebug && GEngine)
	{
		GEngine->AddOnScreenDebugMessage(reinterpret_cast<uint64>(this), SampleInterval * 1.5f, FColor::Cyan,
			FString::Printf(TEXT("OcclusionRatio=%.2f  %s"), OcclusionRatio, bIsEnclosed ? TEXT("ENCLOSED") : TEXT("OPEN")));
	}
}
