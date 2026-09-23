// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineTypes.h"

class UWorld;
struct FCollisionQueryParams;

/**
 * Fires line traces along a caller-supplied set of directions from an origin and reports the
 * fraction of them that were blocked. Both a blocking synchronous path and a non-blocking
 * asynchronous path are provided so callers can choose per frame budget.
 *
 * Game-thread only: async trace completion callbacks are resolved on the game thread as part of
 * UWorld's tick, so this class does no locking.
 */
class OCCLUSIONCHECK_API FTraceOcclusionSampler
{
public:
	FTraceOcclusionSampler();
	~FTraceOcclusionSampler();

	/**
	 * Synchronous. Traces from Origin along each direction in Directions for TraceDistance, and
	 * returns the blocked fraction [0,1]. Returns 0.0 (fully open) if Directions is empty.
	 */
	float SampleSync(const UWorld& World, const FVector& Origin, const TArray<FVector>& Directions,
		float TraceDistance, ECollisionChannel TraceChannel, const FCollisionQueryParams& Params) const;

	/** Asynchronous. Issues one batch. Does nothing while IsBatchInFlight() is true, or if Directions is empty. */
	void StartAsyncBatch(UWorld& World, const FVector& Origin, const TArray<FVector>& Directions,
		float TraceDistance, ECollisionChannel TraceChannel, const FCollisionQueryParams& Params);

	/** True from StartAsyncBatch() until every trace in that batch has returned. */
	bool IsBatchInFlight() const;

	/** True once a completed result is waiting to be taken. */
	bool HasResult() const;

	/** Takes and clears the most recently completed batch's blocked fraction [0,1]. Only valid when HasResult() is true. */
	float TakeResult();

private:
	struct FTraceBatch;

	// Held by TSharedPtr, bound into the async trace delegate via CreateSP(), so an in-flight batch
	// doesn't dangle if this sampler is destroyed before every trace in it has returned; see the .cpp
	// for details.
	TSharedPtr<FTraceBatch> CurrentBatch;
};
