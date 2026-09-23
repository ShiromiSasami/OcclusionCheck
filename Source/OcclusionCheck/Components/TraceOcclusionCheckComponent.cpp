// Copyright Epic Games, Inc. All Rights Reserved.

#include "Components/TraceOcclusionCheckComponent.h"
#include "Trace/SphereTraceDirections.h"
#include "TimerManager.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "DrawDebugHelpers.h"
#include "GameFramework/Actor.h"

DEFINE_LOG_CATEGORY(LogTraceOcclusion);

UTraceOcclusionCheckComponent::UTraceOcclusionCheckComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UTraceOcclusionCheckComponent::BeginPlay()
{
	Super::BeginPlay();

	EnsureDirections();

	UpdateSmoothing();

	GetWorld()->GetTimerManager().SetTimer(SampleTimerHandle, this, &UTraceOcclusionCheckComponent::UpdateSmoothing, SampleInterval, true);
}

void UTraceOcclusionCheckComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorld()->GetTimerManager().ClearTimer(SampleTimerHandle);

	Super::EndPlay(EndPlayReason);
}

void UTraceOcclusionCheckComponent::EnsureDirections()
{
	// Clamped once and used for both the comparison and the generation: NumTraceDirections is
	// BlueprintReadWrite, so a value below the ClampMin can still reach us, and comparing against a
	// clamped count while generating an unclamped one would regenerate the set on every sample.
	const int32 DesiredCount = FMath::Max(4, NumTraceDirections);
	if (CachedDirections.Num() != DesiredCount)
	{
		FSphereTraceDirections::Generate(DesiredCount, CachedDirections);
	}
}

FCollisionQueryParams UTraceOcclusionCheckComponent::MakeQueryParams() const
{
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(TraceOcclusionCheck), bTraceComplex);

	if (bIgnoreOwner)
	{
		QueryParams.AddIgnoredActor(GetOwner());
	}

	for (const TObjectPtr<AActor>& IgnoredActor : IgnoredActors)
	{
		if (IgnoredActor != nullptr)
		{
			QueryParams.AddIgnoredActor(IgnoredActor);
		}
	}

	return QueryParams;
}

void UTraceOcclusionCheckComponent::UpdateSmoothing()
{
	EnsureDirections();

	float RawOcclusion;

	if (!bUseAsyncTrace)
	{
		// bUseAsyncTrace is BlueprintReadWrite, so a batch may have completed after a switch to this path
		// and would otherwise sit unclaimed in the sampler. Discard it here rather than letting a later
		// switch back to async hand the smoother a ratio measured wherever the owner used to be.
		if (TraceSampler.HasResult())
		{
			TraceSampler.TakeResult();
		}

		RawOcclusion = TraceSampler.SampleSync(*GetWorld(), GetComponentLocation(), CachedDirections, TraceDistance, TraceChannel, MakeQueryParams());
		LastRawOcclusion = RawOcclusion;
	}
	else
	{
		if (TraceSampler.HasResult())
		{
			LastRawOcclusion = TraceSampler.TakeResult();
		}

		if (!TraceSampler.IsBatchInFlight())
		{
			TraceSampler.StartAsyncBatch(*GetWorld(), GetComponentLocation(), CachedDirections, TraceDistance, TraceChannel, MakeQueryParams());
		}

		RawOcclusion = LastRawOcclusion;
	}

	const bool bEnclosureChanged = FOcclusionSmoothing::UpdateRatioAndEnclosure(RawOcclusion, SampleInterval, SmoothingSpeed, EnclosedThreshold, OpenThreshold, OcclusionRatio, bIsEnclosed);

	// Both values are read after the update so the pair is a consistent snapshot, matching
	// URuntimeOcclusionCheckComponent::UpdateSmoothing().
	UE_LOG(LogTraceOcclusion, Verbose, TEXT("OcclusionRatio=%.2f bIsEnclosed=%d"), OcclusionRatio, bIsEnclosed);

	if (bEnclosureChanged)
	{
		UE_LOG(LogTraceOcclusion, Log, TEXT("Enclosure state changed: %s"), bIsEnclosed ? TEXT("Enclosed") : TEXT("Open"));
		OnEnclosureStateChanged.Broadcast(bIsEnclosed);
	}

	if (bShowDebug && GEngine)
	{
		GEngine->AddOnScreenDebugMessage(reinterpret_cast<uint64>(this), SampleInterval * 1.5f, FColor::Cyan,
			FString::Printf(TEXT("OcclusionRatio=%.2f  %s  Traces=%d"), OcclusionRatio, bIsEnclosed ? TEXT("ENCLOSED") : TEXT("OPEN"), CachedDirections.Num()));
	}

	DrawDebugTraces();
}

void UTraceOcclusionCheckComponent::DrawDebugTraces() const
{
	if (!bShowDebug)
	{
		return;
	}

	UWorld* World = GetWorld();
	if (World == nullptr)
	{
		return;
	}

	const FVector Origin = GetComponentLocation();
	const FCollisionQueryParams QueryParams = MakeQueryParams();

	for (const FVector& Direction : CachedDirections)
	{
		const FVector End = Origin + Direction * TraceDistance;
		const bool bBlocked = World->LineTraceTestByChannel(Origin, End, TraceChannel, QueryParams);

		DrawDebugLine(World, Origin, End, bBlocked ? FColor::Red : FColor::Green, false, SampleInterval * 1.5f, 0, 1.0f);
	}
}
