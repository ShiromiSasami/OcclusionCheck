// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#include "Bake/OcclusionBakeData.h"
#include "Misc/AutomationTest.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	/** 全点が未書き込み(=開放1.0)状態のベイクグリッドを生成する。 */
	TStrongObjectPtr<UOcclusionBakeData> MakeGrid(const FVector& CellSize, const FIntVector& Dimensions)
	{
		TStrongObjectPtr<UOcclusionBakeData> Data(NewObject<UOcclusionBakeData>());
		Data->BeginBake(FVector::ZeroVector, CellSize, Dimensions);
		return Data;
	}
}

/** グリッドの初期化・境界検証・三線形補間・オーバーフロー防御を確認する。 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOcclusionBakeDataTest, "OcclusionCheck.OcclusionBakeData",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FOcclusionBakeDataTest::RunTest(const FString& Parameters)
{
	constexpr float Tolerance = UE_KINDA_SMALL_NUMBER;
	const FVector CellSize(100.0f, 100.0f, 100.0f);

	{
		TStrongObjectPtr<UOcclusionBakeData> Data(NewObject<UOcclusionBakeData>());
		TestFalse(TEXT("a fresh asset is not a valid grid"), Data->IsValidGrid());
		TestEqual(TEXT("an unbaked asset reads fully open"), Data->SampleOpenFraction(FVector::ZeroVector), 1.0f, Tolerance);
	}

	{
		TStrongObjectPtr<UOcclusionBakeData> Data = MakeGrid(CellSize, FIntVector(2, 2, 2));
		TestEqual(TEXT("BeginBake allocates one sample per grid point"), Data->OpenFractionSamples.Num(), 8);
		TestFalse(TEXT("a grid is not valid until EndBake"), Data->IsValidGrid());

		Data->EndBake();
		TestTrue(TEXT("a baked grid is valid"), Data->IsValidGrid());
		TestEqual(TEXT("unwritten points default to fully open"), Data->SampleOpenFraction(FVector::ZeroVector), 1.0f, Tolerance);
	}

	{
		TStrongObjectPtr<UOcclusionBakeData> Data = MakeGrid(CellSize, FIntVector(2048, 2048, 2048));
		TestEqual(TEXT("an oversized grid allocates nothing"), Data->OpenFractionSamples.Num(), 0);
		TestTrue(TEXT("an oversized grid reports zero dimensions"), Data->Dimensions == FIntVector(0, 0, 0));

		Data->EndBake();
		TestFalse(TEXT("an oversized grid is not valid even after EndBake"), Data->IsValidGrid());
		TestFalse(TEXT("an oversized grid is not marked baked"), Data->bIsBaked);
	}

	{
		TStrongObjectPtr<UOcclusionBakeData> Data = MakeGrid(CellSize, FIntVector(0, 4, 4));
		Data->EndBake();
		TestFalse(TEXT("a zero-width grid is not valid"), Data->IsValidGrid());
		TestFalse(TEXT("a zero-width grid is not marked baked"), Data->bIsBaked);
		TestEqual(TEXT("a zero-width grid reads fully open"), Data->SampleOpenFraction(FVector::ZeroVector), 1.0f, Tolerance);
	}

	{
		TStrongObjectPtr<UOcclusionBakeData> Data = MakeGrid(CellSize, FIntVector(2, 2, 2));

		Data->WriteSample(FIntVector(2, 0, 0), 0.0f);
		TestEqual(TEXT("an out-of-range X does not spill into (0,1,0)"), Data->OpenFractionSamples[2], 1.0f, Tolerance);

		Data->WriteSample(FIntVector(0, 2, 0), 0.0f);
		TestEqual(TEXT("an out-of-range Y does not spill into (0,0,1)"), Data->OpenFractionSamples[4], 1.0f, Tolerance);

		Data->WriteSample(FIntVector(-1, 0, 0), 0.0f);
		Data->WriteSample(FIntVector(0, 0, 2), 0.0f);
		TestFalse(TEXT("rejected writes leave every sample at the default"), Data->OpenFractionSamples.Contains(0.0f));

		Data->WriteSample(FIntVector(1, 0, 1), 0.25f);
		TestEqual(TEXT("an in-range write lands on X + Y*DimX + Z*DimX*DimY"), Data->OpenFractionSamples[1 + 0 * 2 + 1 * 4], 0.25f, Tolerance);
	}

	{
		TStrongObjectPtr<UOcclusionBakeData> Data = MakeGrid(CellSize, FIntVector(2, 2, 2));
		Data->WriteSample(FIntVector(0, 0, 0), 0.0f);
		Data->EndBake();

		TestEqual(TEXT("a grid point returns its own sample"), Data->SampleOpenFraction(FVector(0.0f, 0.0f, 0.0f)), 0.0f, Tolerance);
		TestEqual(TEXT("the neighbouring point is unaffected"), Data->SampleOpenFraction(FVector(100.0f, 0.0f, 0.0f)), 1.0f, Tolerance);

		TestEqual(TEXT("midway along X interpolates"), Data->SampleOpenFraction(FVector(50.0f, 0.0f, 0.0f)), 0.5f, Tolerance);
		TestEqual(TEXT("midway along Y interpolates"), Data->SampleOpenFraction(FVector(0.0f, 50.0f, 0.0f)), 0.5f, Tolerance);
		TestEqual(TEXT("midway along Z interpolates"), Data->SampleOpenFraction(FVector(0.0f, 0.0f, 50.0f)), 0.5f, Tolerance);

		TestEqual(TEXT("far below the grid clamps to the near corner"), Data->SampleOpenFraction(FVector(-10000.0f, -10000.0f, -10000.0f)), 0.0f, Tolerance);
		TestEqual(TEXT("far beyond the grid clamps to the far corner"), Data->SampleOpenFraction(FVector(10000.0f, 10000.0f, 10000.0f)), 1.0f, Tolerance);
	}

	{
		TStrongObjectPtr<UOcclusionBakeData> Data = MakeGrid(FVector::ZeroVector, FIntVector(2, 2, 2));
		Data->WriteSample(FIntVector(0, 0, 0), 0.0f);
		Data->EndBake();

		TestEqual(TEXT("a zero cell size collapses onto the origin point"), Data->SampleOpenFraction(FVector(500.0f, 500.0f, 500.0f)), 0.0f, Tolerance);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
