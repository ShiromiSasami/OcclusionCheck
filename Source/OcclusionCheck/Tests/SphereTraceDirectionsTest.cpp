// Copyright Epic Games, Inc. All Rights Reserved.

#include "Trace/SphereTraceDirections.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

/**
 * Covers FSphereTraceDirections::Generate. UTraceOcclusionCheckComponent's occlusion ratio is just the
 * fraction of these directions that were blocked, so it is only an unbiased estimate while the set stays
 * evenly spread over the sphere -- a property that is easy to break by a constant or index slip and hard
 * to spot by eye.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSphereTraceDirectionsTest, "OcclusionCheck.SphereTraceDirections",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FSphereTraceDirectionsTest::RunTest(const FString& Parameters)
{
	{
		// Degenerate counts produce nothing rather than a partially filled array.
		TArray<FVector> Directions;
		FSphereTraceDirections::Generate(0, Directions);
		TestEqual(TEXT("zero directions yields an empty set"), Directions.Num(), 0);

		FSphereTraceDirections::Generate(-8, Directions);
		TestEqual(TEXT("a negative count yields an empty set"), Directions.Num(), 0);
	}

	{
		// The output array is reset, not appended to, so a smaller regeneration doesn't leave stale
		// directions behind from a previous larger call.
		TArray<FVector> Directions;
		FSphereTraceDirections::Generate(64, Directions);
		TestEqual(TEXT("64 directions requested"), Directions.Num(), 64);

		FSphereTraceDirections::Generate(16, Directions);
		TestEqual(TEXT("regenerating smaller replaces rather than appends"), Directions.Num(), 16);
	}

	{
		constexpr int32 NumDirections = 128;
		TArray<FVector> Directions;
		FSphereTraceDirections::Generate(NumDirections, Directions);

		// Every direction must be a unit vector: the component multiplies each by TraceDistance, so a
		// short vector would quietly shorten that trace.
		double WorstLengthError = 0.0;
		for (const FVector& Direction : Directions)
		{
			WorstLengthError = FMath::Max(WorstLengthError, FMath::Abs(Direction.Size() - 1.0));
		}
		TestTrue(TEXT("every direction is unit length"), WorstLengthError < UE_KINDA_SMALL_NUMBER);

		// An even spread has no net bias, so the directions very nearly cancel out. A set collapsed onto
		// one hemisphere -- the usual symptom of a sign or offset mistake -- would not.
		FVector Sum = FVector::ZeroVector;
		for (const FVector& Direction : Directions)
		{
			Sum += Direction;
		}
		TestTrue(TEXT("the direction set has no net bias"), Sum.Size() < 0.1);

		// Coverage reaches both poles rather than bunching around the equator.
		double MinZ = TNumericLimits<double>::Max();
		double MaxZ = TNumericLimits<double>::Lowest();
		for (const FVector& Direction : Directions)
		{
			MinZ = FMath::Min(MinZ, Direction.Z);
			MaxZ = FMath::Max(MaxZ, Direction.Z);
		}
		TestTrue(TEXT("coverage reaches near the bottom pole"), MinZ < -0.98);
		TestTrue(TEXT("coverage reaches near the top pole"), MaxZ > 0.98);

		// No two directions coincide; duplicates would waste traces and skew the ratio toward whatever
		// the duplicated direction happens to hit.
		double SmallestSeparation = TNumericLimits<double>::Max();
		for (int32 IndexA = 0; IndexA < Directions.Num(); ++IndexA)
		{
			for (int32 IndexB = IndexA + 1; IndexB < Directions.Num(); ++IndexB)
			{
				SmallestSeparation = FMath::Min(SmallestSeparation, FVector::Dist(Directions[IndexA], Directions[IndexB]));
			}
		}
		TestTrue(TEXT("no two directions coincide"), SmallestSeparation > UE_KINDA_SMALL_NUMBER);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
