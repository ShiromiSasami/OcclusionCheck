// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#include "Components/TraceOcclusionCheckComponent.h"
#include "Trace/DefaultTraceDirections.h"
#if WITH_EDITOR
#include "Trace/SphereTraceDirections.h"
#include "UObject/ObjectSaveContext.h"
#include "UObject/UnrealType.h"
#endif
#include "Engine/World.h"
#include "DrawDebugHelpers.h"
#include "GameFramework/Actor.h"

UTraceOcclusionCheckComponent::UTraceOcclusionCheckComponent()
{
	CachedDirections.Append(DefaultTraceDirections::Values, UE_ARRAY_COUNT(DefaultTraceDirections::Values));
}

void UTraceOcclusionCheckComponent::BeginPlay()
{
	Super::BeginPlay();

	if (CachedDirections.Num() != NumTraceDirections)
	{
		UE_LOG(LogTemp, Error, TEXT("%s: Trace directions are not prepared. Save the component in the editor before running."), *GetPathName());
		return;
	}

	StartSampling();
}

void UTraceOcclusionCheckComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	StopSampling();

	Super::EndPlay(EndPlayReason);
}

void UTraceOcclusionCheckComponent::OnRegister()
{
	Super::OnRegister();
#if WITH_EDITOR
	if (GetWorld() && !GetWorld()->IsGameWorld())
	{
		RebuildDirections();
	}
#endif
}

#if WITH_EDITOR
void UTraceOcclusionCheckComponent::RebuildDirections()
{
	if (IsRunningGame() || (GetWorld() && GetWorld()->IsGameWorld()))
	{
		return;
	}
	NumTraceDirections = FMath::Max(4, NumTraceDirections);
	FSphereTraceDirections::Generate(NumTraceDirections, CachedDirections);
}

void UTraceOcclusionCheckComponent::PostLoad()
{
	Super::PostLoad();
	RebuildDirections();
}

void UTraceOcclusionCheckComponent::PreSave(FObjectPreSaveContext SaveContext)
{
	RebuildDirections();
	Super::PreSave(SaveContext);
}

void UTraceOcclusionCheckComponent::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	// Super側でコンポーネントが再構築される前に更新する。
	RebuildDirections();
	Super::PostEditChangeProperty(PropertyChangedEvent);
}

bool UTraceOcclusionCheckComponent::CanEditChange(const FProperty* InProperty) const
{
	if (InProperty && InProperty->GetFName() == GET_MEMBER_NAME_CHECKED(UTraceOcclusionCheckComponent, NumTraceDirections)
		&& (IsRunningGame() || (GetWorld() && GetWorld()->IsGameWorld())))
	{
		return false;
	}
	return Super::CanEditChange(InProperty);
}
#endif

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

float UTraceOcclusionCheckComponent::SampleRawOcclusion()
{
	if (!bUseAsyncTrace)
	{
		// 非同期から切り替えた直後に残ったバッチを捨て、同期の線分が上書きされないようにする。
		if (TraceSampler.HasResult())
		{
			TraceSampler.TakeResult();
		}

		LastRawOcclusion = TraceSampler.SampleSync(*GetWorld(), GetComponentLocation(), CachedDirections, TraceDistance, TraceChannel, MakeQueryParams());
		return LastRawOcclusion;
	}

	if (TraceSampler.HasResult())
	{
		LastRawOcclusion = TraceSampler.TakeResult();
	}

	if (!TraceSampler.IsBatchInFlight())
	{
		TraceSampler.StartAsyncBatch(*GetWorld(), GetComponentLocation(), CachedDirections, TraceDistance, TraceChannel, MakeQueryParams());
	}

	return LastRawOcclusion;
}

FString UTraceOcclusionCheckComponent::GetDebugDetail() const
{
	return FString::Printf(TEXT("  Traces=%d"), CachedDirections.Num());
}

void UTraceOcclusionCheckComponent::DrawMethodDebug() const
{
	UWorld* World = GetWorld();
	if (World == nullptr)
	{
		return;
	}

	for (const FTraceOcclusionLine& Line : TraceSampler.GetLastLines())
	{
		DrawDebugLine(World, Line.Start, Line.End, Line.bBlocked ? FColor::Red : FColor::Green,
			false, SampleInterval * 1.5f, 0, 1.0f);
	}
}
