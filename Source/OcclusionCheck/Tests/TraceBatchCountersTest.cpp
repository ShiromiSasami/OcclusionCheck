// Copyright Epic Games, Inc. All Rights Reserved.

#include "Trace/TraceBatchCounters.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

/**
 * Covers FTraceBatchCounters and ComputeBlockedFraction. FTraceOcclusionSampler's async path only
 * finalizes how many traces it managed to issue *after* it finishes issuing them, rather than
 * assuming the requested count up front. That distinction only matters when a batch fails to issue
 * any traces at all: while every trace issues successfully -- the normal case -- a naive
 * assume-the-request-count implementation keeps working fine too. The failure only shows up when
 * SetIssuedCount(0) never happens to be followed by any NotifyTraceCompleted calls, at which point
 * IsBatchInFlight() would stay true forever and the component would freeze on its last value -- no
 * log, and the build still compiles. This test isolates just the counting logic so that regression
 * is caught without needing an actual failed async trace to reproduce it.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTraceBatchCountersTest, "OcclusionCheck.TraceBatchCounters",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FTraceBatchCountersTest::RunTest(const FString& Parameters)
{
	{
		// A freshly constructed batch has not been told how many traces to expect, and none have
		// completed, so it must not report itself as complete.
		FTraceBatchCounters Counters;
		TestFalse(TEXT("a brand new batch is not complete"), Counters.IsComplete());
	}

	{
		// Completions that land before the issued count is finalized must not complete the batch on
		// their own -- the batch is still mid-issue and does not yet know its true denominator.
		FTraceBatchCounters Counters;
		Counters.NotifyTraceCompleted(false);
		Counters.NotifyTraceCompleted(false);
		Counters.NotifyTraceCompleted(false);
		TestFalse(TEXT("completions received before the issued count is set do not complete the batch"), Counters.IsComplete());

		// Once the issue loop finishes and reports the true count, a batch that already had every
		// completion land mid-issue must complete immediately.
		Counters.SetIssuedCount(3);
		TestTrue(TEXT("finalizing the issued count completes a batch whose completions already landed"), Counters.IsComplete());
	}

	{
		// The ordinary case: the issued count is known up front and completions trickle in one at a
		// time, only completing once every issued trace has reported back.
		FTraceBatchCounters Counters;
		Counters.SetIssuedCount(4);
		Counters.NotifyTraceCompleted(false);
		TestFalse(TEXT("a batch with 1 of 4 completions is not complete"), Counters.IsComplete());
		Counters.NotifyTraceCompleted(false);
		TestFalse(TEXT("a batch with 2 of 4 completions is not complete"), Counters.IsComplete());
		Counters.NotifyTraceCompleted(false);
		TestFalse(TEXT("a batch with 3 of 4 completions is not complete"), Counters.IsComplete());
		Counters.NotifyTraceCompleted(false);
		TestTrue(TEXT("a batch with all 4 of 4 completions is complete"), Counters.IsComplete());
	}

	{
		// This is the main point of this test: a batch that fails to issue any traces at all must
		// complete on the spot, because no NotifyTraceCompleted callback will ever arrive to complete
		// it later. Without this, the batch would stay in-flight forever and the sampler would freeze.
		FTraceBatchCounters Counters;
		Counters.SetIssuedCount(0);
		TestTrue(TEXT("a batch that issued zero traces completes immediately, otherwise it would stay in-flight forever with no callback ever arriving to complete it"), Counters.IsComplete());
	}

	{
		// A negative issued count is a defensive edge case that must be treated the same as zero.
		FTraceBatchCounters Counters;
		Counters.SetIssuedCount(-1);
		TestTrue(TEXT("a negative issued count also completes immediately as a defensive fallback"), Counters.IsComplete());
	}

	{
		// Every completed trace was blocked, so the fraction is 1.
		FTraceBatchCounters Counters;
		Counters.SetIssuedCount(4);
		for (int32 Index = 0; Index < 4; ++Index)
		{
			Counters.NotifyTraceCompleted(true);
		}
		TestTrue(TEXT("all traces blocked yields a blocked fraction of 1"), FMath::IsNearlyEqual(Counters.GetBlockedFraction(), 1.0f));
	}

	{
		// No completed trace was blocked, so the fraction is 0.
		FTraceBatchCounters Counters;
		Counters.SetIssuedCount(4);
		for (int32 Index = 0; Index < 4; ++Index)
		{
			Counters.NotifyTraceCompleted(false);
		}
		TestTrue(TEXT("no traces blocked yields a blocked fraction of 0"), FMath::IsNearlyEqual(Counters.GetBlockedFraction(), 0.0f));
	}

	{
		// A mix of blocked and unblocked traces yields the expected midpoint fraction.
		FTraceBatchCounters Counters;
		Counters.SetIssuedCount(4);
		Counters.NotifyTraceCompleted(true);
		Counters.NotifyTraceCompleted(true);
		Counters.NotifyTraceCompleted(false);
		Counters.NotifyTraceCompleted(false);
		TestTrue(TEXT("half the traces blocked yields a blocked fraction of 0.5"), FMath::IsNearlyEqual(Counters.GetBlockedFraction(), 0.5f));
	}

	{
		// A batch that issued zero traces must report a fully-open fraction of 0 rather than dividing
		// by zero.
		FTraceBatchCounters Counters;
		Counters.SetIssuedCount(0);
		TestTrue(TEXT("a batch that issued zero traces reports a blocked fraction of 0 with no divide by zero"), FMath::IsNearlyEqual(Counters.GetBlockedFraction(), 0.0f));
	}

	{
		// The fraction divides by the issued count, not the completed count or some other total, so
		// this must equal 0.5 once both completions have landed and not before.
		FTraceBatchCounters Counters;
		Counters.SetIssuedCount(2);
		Counters.NotifyTraceCompleted(true);
		Counters.NotifyTraceCompleted(false);
		TestTrue(TEXT("the blocked fraction is computed against the issued count as its denominator"), FMath::IsNearlyEqual(Counters.GetBlockedFraction(), 0.5f));
	}

	{
		// ComputeBlockedFraction in isolation: an ordinary non-degenerate ratio.
		const float Result = ComputeBlockedFraction(3, 6);
		TestTrue(TEXT("ComputeBlockedFraction(3, 6) is 0.5"), FMath::IsNearlyEqual(Result, 0.5f));
	}

	{
		// Zero over zero must not divide by zero, and must return 0.
		const float Result = ComputeBlockedFraction(0, 0);
		TestTrue(TEXT("ComputeBlockedFraction(0, 0) is 0 with no divide by zero"), FMath::IsNearlyEqual(Result, 0.0f));
	}

	{
		// A zero denominator returns 0 regardless of the numerator.
		const float Result = ComputeBlockedFraction(5, 0);
		TestTrue(TEXT("ComputeBlockedFraction(5, 0) is 0 because the denominator is zero"), FMath::IsNearlyEqual(Result, 0.0f));
	}

	{
		// A fully blocked ratio returns exactly 1.
		const float Result = ComputeBlockedFraction(7, 7);
		TestTrue(TEXT("ComputeBlockedFraction(7, 7) is 1"), FMath::IsNearlyEqual(Result, 1.0f));
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
