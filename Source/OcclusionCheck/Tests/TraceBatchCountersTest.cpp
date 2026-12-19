// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#include "Trace/TraceBatchCounters.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

/** 発行数確定前後の完了通知処理とブロック率算出の境界条件を確認する。 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTraceBatchCountersTest, "OcclusionCheck.TraceBatchCounters",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FTraceBatchCountersTest::RunTest(const FString& Parameters)
{
	{
		FTraceBatchCounters Counters;
		TestFalse(TEXT("a brand new batch is not complete"), Counters.IsComplete());
	}

	{
		FTraceBatchCounters Counters;
		Counters.NotifyTraceCompleted(false);
		Counters.NotifyTraceCompleted(false);
		Counters.NotifyTraceCompleted(false);
		TestFalse(TEXT("completions received before the issued count is set do not complete the batch"), Counters.IsComplete());

		Counters.SetIssuedCount(3);
		TestTrue(TEXT("finalizing the issued count completes a batch whose completions already landed"), Counters.IsComplete());
	}

	{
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
		FTraceBatchCounters Counters;
		Counters.SetIssuedCount(0);
		TestTrue(TEXT("a batch that issued zero traces completes immediately, otherwise it would stay in-flight forever with no callback ever arriving to complete it"), Counters.IsComplete());
	}

	{
		FTraceBatchCounters Counters;
		Counters.SetIssuedCount(-1);
		TestTrue(TEXT("a negative issued count also completes immediately as a defensive fallback"), Counters.IsComplete());
	}

	{
		FTraceBatchCounters Counters;
		Counters.SetIssuedCount(4);
		for (int32 Index = 0; Index < 4; ++Index)
		{
			Counters.NotifyTraceCompleted(true);
		}
		TestTrue(TEXT("all traces blocked yields a blocked fraction of 1"), FMath::IsNearlyEqual(Counters.GetBlockedFraction(), 1.0f));
	}

	{
		FTraceBatchCounters Counters;
		Counters.SetIssuedCount(4);
		for (int32 Index = 0; Index < 4; ++Index)
		{
			Counters.NotifyTraceCompleted(false);
		}
		TestTrue(TEXT("no traces blocked yields a blocked fraction of 0"), FMath::IsNearlyEqual(Counters.GetBlockedFraction(), 0.0f));
	}

	{
		FTraceBatchCounters Counters;
		Counters.SetIssuedCount(4);
		Counters.NotifyTraceCompleted(true);
		Counters.NotifyTraceCompleted(true);
		Counters.NotifyTraceCompleted(false);
		Counters.NotifyTraceCompleted(false);
		TestTrue(TEXT("half the traces blocked yields a blocked fraction of 0.5"), FMath::IsNearlyEqual(Counters.GetBlockedFraction(), 0.5f));
	}

	{
		FTraceBatchCounters Counters;
		Counters.SetIssuedCount(0);
		TestTrue(TEXT("a batch that issued zero traces reports a blocked fraction of 0 with no divide by zero"), FMath::IsNearlyEqual(Counters.GetBlockedFraction(), 0.0f));
	}

	{
		FTraceBatchCounters Counters;
		Counters.SetIssuedCount(2);
		Counters.NotifyTraceCompleted(true);
		Counters.NotifyTraceCompleted(false);
		TestTrue(TEXT("the blocked fraction is computed against the issued count as its denominator"), FMath::IsNearlyEqual(Counters.GetBlockedFraction(), 0.5f));
	}

	{
		const float Result = ComputeBlockedFraction(3, 6);
		TestTrue(TEXT("ComputeBlockedFraction(3, 6) is 0.5"), FMath::IsNearlyEqual(Result, 0.5f));
	}

	{
		const float Result = ComputeBlockedFraction(0, 0);
		TestTrue(TEXT("ComputeBlockedFraction(0, 0) is 0 with no divide by zero"), FMath::IsNearlyEqual(Result, 0.0f));
	}

	{
		const float Result = ComputeBlockedFraction(5, 0);
		TestTrue(TEXT("ComputeBlockedFraction(5, 0) is 0 because the denominator is zero"), FMath::IsNearlyEqual(Result, 0.0f));
	}

	{
		const float Result = ComputeBlockedFraction(7, 7);
		TestTrue(TEXT("ComputeBlockedFraction(7, 7) is 1"), FMath::IsNearlyEqual(Result, 1.0f));
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
