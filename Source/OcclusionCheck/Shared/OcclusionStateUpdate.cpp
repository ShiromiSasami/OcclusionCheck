// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#include "Shared/OcclusionStateUpdate.h"
#include "Shared/OcclusionSmoothing.h"
#include "Components/SceneComponent.h"
#include "Engine/Engine.h"

DEFINE_LOG_CATEGORY(LogOcclusionCheck);

void FOcclusionStateUpdate::Apply(const USceneComponent& Owner, float RawOcclusion,
	const FOcclusionStateSettings& Settings, const FString& DebugDetail,
	FOnEnclosureStateChanged& OnEnclosureStateChanged,
	float& InOutOcclusionRatio, bool& InOutIsEnclosed)
{
	const bool bEnclosureChanged = FOcclusionSmoothing::UpdateRatioAndEnclosure(RawOcclusion, Settings.SampleInterval,
		Settings.SmoothingSpeed, Settings.EnclosedThreshold, Settings.OpenThreshold, InOutOcclusionRatio, InOutIsEnclosed);

	UE_LOG(LogOcclusionCheck, Verbose, TEXT("%s: OcclusionRatio=%.2f bIsEnclosed=%d"),
		*Owner.GetName(), InOutOcclusionRatio, InOutIsEnclosed);

	if (bEnclosureChanged)
	{
		UE_LOG(LogOcclusionCheck, Log, TEXT("Enclosure state changed on %s: %s"),
			*Owner.GetName(), InOutIsEnclosed ? TEXT("Enclosed") : TEXT("Open"));
		OnEnclosureStateChanged.Broadcast(InOutIsEnclosed);
	}

	if (Settings.bShowDebug && GEngine)
	{
		GEngine->AddOnScreenDebugMessage(reinterpret_cast<uint64>(&Owner), Settings.SampleInterval * 1.5f, FColor::Cyan,
			FString::Printf(TEXT("OcclusionRatio=%.2f  %s%s"), InOutOcclusionRatio,
				InOutIsEnclosed ? TEXT("ENCLOSED") : TEXT("OPEN"), *DebugDetail));
	}
}
