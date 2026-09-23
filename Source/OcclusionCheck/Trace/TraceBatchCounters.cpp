// Copyright Epic Games, Inc. All Rights Reserved.

#include "Trace/TraceBatchCounters.h"

float ComputeBlockedFraction(int32 BlockedCount, int32 TotalCount)
{
	return (TotalCount > 0) ? static_cast<float>(BlockedCount) / static_cast<float>(TotalCount) : 0.0f;
}

void FTraceBatchCounters::NotifyTraceCompleted(bool bBlocked)
{
	if (bBlocked)
	{
		++BlockedCount;
	}
	++CompletedCount;
	UpdateCompletion();
}

void FTraceBatchCounters::SetIssuedCount(int32 InIssuedCount)
{
	IssuedCount = InIssuedCount;

	if (IssuedCount <= 0)
	{
		// Nothing was queued, so no callback will ever arrive. Complete the batch immediately;
		// GetBlockedFraction() reports fully open for it, matching the module's "unsampled = open" convention.
		bComplete = true;
		return;
	}

	// Guards against a completion that landed while the caller was still issuing.
	UpdateCompletion();
}

float FTraceBatchCounters::GetBlockedFraction() const
{
	return ComputeBlockedFraction(BlockedCount, IssuedCount);
}

void FTraceBatchCounters::UpdateCompletion()
{
	// IssuedCount is only finalized after SetIssuedCount() has been called, so completion is
	// re-evaluated from both sides (here and there) rather than only from the callback: a batch whose
	// traces all failed to queue has nothing to call back at all.
	if (IssuedCount > 0 && CompletedCount >= IssuedCount)
	{
		bComplete = true;
	}
}
