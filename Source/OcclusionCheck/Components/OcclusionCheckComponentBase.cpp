// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#include "Components/OcclusionCheckComponentBase.h"
#include "Shared/OcclusionStateUpdate.h"
#include "TimerManager.h"
#include "Engine/World.h"

UOcclusionCheckComponentBase::UOcclusionCheckComponentBase()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UOcclusionCheckComponentBase::StartSampling()
{
	UpdateSmoothing();

	GetWorld()->GetTimerManager().SetTimer(SampleTimerHandle, this, &UOcclusionCheckComponentBase::UpdateSmoothing, SampleInterval, true);
}

void UOcclusionCheckComponentBase::StopSampling()
{
	GetWorld()->GetTimerManager().ClearTimer(SampleTimerHandle);
}

void UOcclusionCheckComponentBase::UpdateSmoothing()
{
	FOcclusionStateUpdate::Apply(*this, SampleRawOcclusion(),
		{ SampleInterval, SmoothingSpeed, EnclosedThreshold, OpenThreshold, bShowDebug },
		GetDebugDetail(), OnEnclosureStateChanged, OcclusionRatio, bIsEnclosed);

	if (bShowDebug)
	{
		DrawMethodDebug();
	}
}
