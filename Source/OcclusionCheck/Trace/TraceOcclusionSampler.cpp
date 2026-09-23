// Copyright Epic Games, Inc. All Rights Reserved.

#include "Trace/TraceOcclusionSampler.h"
#include "Trace/TraceBatchCounters.h"
#include "Engine/World.h"
#include "WorldCollision.h"
#include "CollisionQueryParams.h"

/**
 * Per-batch state for an in-flight async trace request. Bound into FTraceDelegate::CreateSP(), which
 * only holds a weak reference to its bound object; if the owning FTraceOcclusionSampler (and this
 * batch with it, via CurrentBatch) is destroyed before every trace has returned, CreateSP simply
 * skips the callback instead of calling into freed memory. This is what lets FTraceOcclusionSampler
 * be held as a plain value member on a component that may be destroyed mid-batch.
 *
 * The counting itself lives in FTraceBatchCounters so it can be verified without a world; this type
 * only turns a UE trace result into the blocked/not-blocked bit that feeds it.
 */
struct FTraceOcclusionSampler::FTraceBatch
{
	FTraceBatchCounters Counters;

	// Called on the game thread: async trace completions are resolved as part of UWorld's tick, never
	// off the game thread, so these counters need no locking.
	void OnTraceCompleted(const FTraceHandle& Handle, FTraceDatum& Datum)
	{
		bool bBlocked = false;
		for (const FHitResult& Hit : Datum.OutHits)
		{
			if (Hit.bBlockingHit)
			{
				bBlocked = true;
				break;
			}
		}

		Counters.NotifyTraceCompleted(bBlocked);
	}
};

FTraceOcclusionSampler::FTraceOcclusionSampler() = default;
FTraceOcclusionSampler::~FTraceOcclusionSampler() = default;

float FTraceOcclusionSampler::SampleSync(const UWorld& World, const FVector& Origin, const TArray<FVector>& Directions,
	float TraceDistance, ECollisionChannel TraceChannel, const FCollisionQueryParams& Params) const
{
	if (Directions.Num() == 0 || TraceDistance <= 0.0f)
	{
		return 0.0f;
	}

	int32 BlockedCount = 0;
	for (const FVector& Direction : Directions)
	{
		if (World.LineTraceTestByChannel(Origin, Origin + Direction * TraceDistance, TraceChannel, Params))
		{
			++BlockedCount;
		}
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

	// CreateSP() only keeps a weak reference to CurrentBatch, so if this sampler is destroyed while
	// traces are still in flight, the batch is freed and the callback below is simply never invoked.
	const FTraceDelegate Delegate = FTraceDelegate::CreateSP(CurrentBatch.ToSharedRef(), &FTraceBatch::OnTraceCompleted);

	// AsyncLineTraceByChannel can refuse a trace, so what was issued is counted here rather than assumed
	// from Directions.Num(); see the commit below the loop for why that distinction matters.
	int32 IssuedCount = 0;
	for (const FVector& Direction : Directions)
	{
		// EAsyncTraceType::Test: we only need to know whether each direction is blocked, not where or
		// by what, so the cheapest trace test is enough.
		const FTraceHandle Handle = World.AsyncLineTraceByChannel(EAsyncTraceType::Test, Origin, Origin + Direction * TraceDistance, TraceChannel,
			Params, FCollisionResponseParams::DefaultResponseParam, &Delegate);

		if (Handle.IsValid())
		{
			++IssuedCount;
		}
	}

	// Committed only once every trace has been issued. Completion is measured against this count, so
	// seeding it with the requested count would strand the batch in flight forever whenever a trace
	// failed to queue: there would be no callback to make up the difference, IsBatchInFlight() would
	// never clear, and the component would silently freeze on its last value with no way back.
	// FTraceBatchCounters handles both the "nothing was queued" case and a completion that landed while
	// the loop above was still issuing.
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

	// A batch whose traces all failed to queue legitimately issued zero traces; FTraceBatchCounters
	// reports fully open for it instead of dividing by zero.
	const float Result = CurrentBatch->Counters.GetBlockedFraction();
	CurrentBatch.Reset();
	return Result;
}
