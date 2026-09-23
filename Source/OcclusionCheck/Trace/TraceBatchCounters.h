// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/**
 * Counts how many traces an in-flight async batch issued, how many have come back, and how many of
 * those were blocked, and decides when the batch is done. Reading a UE trace result (finding a
 * blocking hit inside an FTraceDatum) is left to the caller, so this type has no dependency on a
 * world or any engine trace type and can be exercised in isolation.
 */
struct OCCLUSIONCHECK_API FTraceBatchCounters
{
	/** Records one returned trace. Game-thread only; UE resolves async trace completions as part of UWorld's tick. */
	void NotifyTraceCompleted(bool bBlocked);

	/**
	 * Commits the number of traces that were actually issued. Call this exactly once, after the batch
	 * has finished issuing every trace. Do not seed this with the requested count ahead of time: traces
	 * that failed to queue never call back, so completed count would never reach the requested count and
	 * IsComplete() would stay false forever, leaving the caller unable to start another batch. If
	 * InIssuedCount is zero or negative, no callback will ever arrive, so the batch is completed
	 * immediately.
	 */
	void SetIssuedCount(int32 InIssuedCount);

	/** Whether every issued trace has completed. */
	bool IsComplete() const { return bComplete; }

	/** Fraction of issued traces that were blocked, in [0,1]. A batch that issued nothing reports 0 (fully open), matching the module's "unsampled = open" convention. */
	float GetBlockedFraction() const;

private:
	void UpdateCompletion();

	int32 IssuedCount = 0;
	int32 CompletedCount = 0;
	int32 BlockedCount = 0;
	bool bComplete = false;
};

/** Shared "blocked / total" ratio, with the 0 = fully open convention for a total of zero, so the sync and async paths compute the fraction the same way. */
OCCLUSIONCHECK_API float ComputeBlockedFraction(int32 BlockedCount, int32 TotalCount);
