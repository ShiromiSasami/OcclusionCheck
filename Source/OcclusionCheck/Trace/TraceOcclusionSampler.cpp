// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#include "Trace/TraceOcclusionSampler.h"
#include "Trace/TraceBatchCounters.h"
#include "Engine/World.h"
#include "WorldCollision.h"
#include "CollisionQueryParams.h"
#include "Engine/HitResult.h"

/** 発行中の非同期トレースバッチ1件分の状態。CreateSP()の弱参照で束縛される。 */
struct FTraceOcclusionSampler::FTraceBatch
{
	FTraceBatchCounters Counters;

	/** 完了した線分。Datumが始点と終点を持つので、発行順に返らなくても対応付けが要らない。 */
	TArray<FTraceOcclusionLine> Lines;

	/** トレース1件の完了を受け取り、遮蔽の有無をCountersと線分リストへ記録する。 */
	void OnTraceCompleted(const FTraceHandle& Handle, FTraceDatum& Datum)
	{
		const bool bBlocked = FHitResult::GetFirstBlockingHit(Datum.OutHits) != nullptr;

		Lines.Add(FTraceOcclusionLine{ Datum.Start, Datum.End, bBlocked });
		Counters.NotifyTraceCompleted(bBlocked);
	}
};

FTraceOcclusionSampler::FTraceOcclusionSampler() = default;
FTraceOcclusionSampler::~FTraceOcclusionSampler() = default;

float FTraceOcclusionSampler::SampleSync(const UWorld& World, const FVector& Origin, const TArray<FVector>& Directions,
	float TraceDistance, ECollisionChannel TraceChannel, const FCollisionQueryParams& Params)
{
	LastLines.Reset(Directions.Num());

	if (Directions.Num() == 0 || TraceDistance <= 0.0f)
	{
		return 0.0f;
	}

	int32 BlockedCount = 0;
	for (const FVector& Direction : Directions)
	{
		const FVector End = Origin + Direction * TraceDistance;
		const bool bBlocked = World.LineTraceTestByChannel(Origin, End, TraceChannel, Params);

		LastLines.Add(FTraceOcclusionLine{ Origin, End, bBlocked });
		BlockedCount += bBlocked ? 1 : 0;
	}

	return ComputeBlockedFraction(BlockedCount, Directions.Num());
}

void FTraceOcclusionSampler::StartAsyncBatch(UWorld& World, const FVector& Origin, const TArray<FVector>& Directions,
	float TraceDistance, ECollisionChannel TraceChannel, const FCollisionQueryParams& Params)
{
	if (IsBatchInFlight() || Directions.Num() == 0 || TraceDistance <= 0.0f)
	{
		return;
	}

	CurrentBatch = MakeShared<FTraceBatch>();

	const FTraceDelegate Delegate = FTraceDelegate::CreateSP(CurrentBatch.ToSharedRef(), &FTraceBatch::OnTraceCompleted);

	int32 IssuedCount = 0;
	for (const FVector& Direction : Directions)
	{
		const FTraceHandle Handle = World.AsyncLineTraceByChannel(EAsyncTraceType::Test, Origin, Origin + Direction * TraceDistance, TraceChannel,
			Params, FCollisionResponseParams::DefaultResponseParam, &Delegate);

		if (Handle.IsValid())
		{
			++IssuedCount;
		}
	}

	CurrentBatch->Counters.SetIssuedCount(IssuedCount);
}

bool FTraceOcclusionSampler::IsBatchInFlight() const
{
	return CurrentBatch.IsValid() && !CurrentBatch->Counters.IsComplete();
}

bool FTraceOcclusionSampler::HasResult() const
{
	return CurrentBatch.IsValid() && CurrentBatch->Counters.IsComplete();
}

float FTraceOcclusionSampler::TakeResult()
{
	if (!HasResult())
	{
		return 0.0f;
	}

	const float Result = CurrentBatch->Counters.GetBlockedFraction();
	LastLines = MoveTemp(CurrentBatch->Lines);
	CurrentBatch.Reset();
	return Result;
}
