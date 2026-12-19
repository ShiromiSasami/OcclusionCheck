// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#include "Trace/SphereTraceDirections.h"
#include "Trace/DefaultTraceDirections.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

/** 生成される方向集合が単位長・無偏り・両極到達・重複無しであることを確認する。 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSphereTraceDirectionsTest, "OcclusionCheck.SphereTraceDirections",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FSphereTraceDirectionsTest::RunTest(const FString& Parameters)
{
	{
		TArray<FVector> Directions;
		FSphereTraceDirections::Generate(0, Directions);
		TestEqual(TEXT("zero directions yields an empty set"), Directions.Num(), 0);

		FSphereTraceDirections::Generate(-8, Directions);
		TestEqual(TEXT("a negative count yields an empty set"), Directions.Num(), 0);
	}

	{
		TArray<FVector> Directions;
		FSphereTraceDirections::Generate(64, Directions);
		TestEqual(TEXT("64 directions requested"), Directions.Num(), 64);
		TestEqual(TEXT("precomputed default count"), static_cast<int32>(UE_ARRAY_COUNT(DefaultTraceDirections::Values)), 64);
		for (int32 Index = 0; Index < Directions.Num(); ++Index)
		{
			TestTrue(TEXT("precomputed default matches the editor generator"),
				Directions[Index].Equals(DefaultTraceDirections::Values[Index], 1.e-12));
		}


		FSphereTraceDirections::Generate(16, Directions);
		TestEqual(TEXT("regenerating smaller replaces rather than appends"), Directions.Num(), 16);
	}

	{
		constexpr int32 NumDirections = 128;
		TArray<FVector> Directions;
		FSphereTraceDirections::Generate(NumDirections, Directions);

		double WorstLengthError = 0.0;
		for (const FVector& Direction : Directions)
		{
			WorstLengthError = FMath::Max(WorstLengthError, FMath::Abs(Direction.Size() - 1.0));
		}
		TestTrue(TEXT("every direction is unit length"), WorstLengthError < UE_KINDA_SMALL_NUMBER);

		FVector Sum = FVector::ZeroVector;
		for (const FVector& Direction : Directions)
		{
			Sum += Direction;
		}
		TestTrue(TEXT("the direction set has no net bias"), Sum.Size() < 0.1);

		double MinZ = TNumericLimits<double>::Max();
		double MaxZ = TNumericLimits<double>::Lowest();
		for (const FVector& Direction : Directions)
		{
			MinZ = FMath::Min(MinZ, Direction.Z);
			MaxZ = FMath::Max(MaxZ, Direction.Z);
		}
		TestTrue(TEXT("coverage reaches near the bottom pole"), MinZ < -0.98);
		TestTrue(TEXT("coverage reaches near the top pole"), MaxZ > 0.98);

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
