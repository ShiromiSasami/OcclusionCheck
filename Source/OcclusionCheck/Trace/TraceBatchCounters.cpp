// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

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
		bComplete = true;
		return;
	}

	UpdateCompletion();
}

float FTraceBatchCounters::GetBlockedFraction() const
{
	return ComputeBlockedFraction(BlockedCount, IssuedCount);
}

void FTraceBatchCounters::UpdateCompletion()
{
	if (IssuedCount > 0 && CompletedCount >= IssuedCount)
	{
		bComplete = true;
	}
}
