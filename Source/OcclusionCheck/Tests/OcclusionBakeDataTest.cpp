// Copyright Epic Games, Inc. All Rights Reserved.

#include "Bake/OcclusionBakeData.h"
#include "Misc/AutomationTest.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	/** A grid of Dimensions points, every sample left at the "unsampled = open" default of 1.0. */
	TStrongObjectPtr<UOcclusionBakeData> MakeGrid(const FVector& CellSize, const FIntVector& Dimensions)
	{
		TStrongObjectPtr<UOcclusionBakeData> Data(NewObject<UOcclusionBakeData>());
		Data->BeginBake(FVector::ZeroVector, CellSize, Dimensions);
		return Data;
	}
}

/**
 * Covers UOcclusionBakeData: the flattened grid the bake writes and UBakedOcclusionCheckComponent reads
 * back. Three separate fixes have landed in this class (the int32 overflow in IsValidGrid()/BeginBake(),
 * the per-axis validation in WriteSample(), and the allocation-failure signal BakeOcclusion() now checks)
 * and none of them left a regression test behind. Every entry point here is pure arithmetic over a
 * TArray<float>, so these need no world, level or lighting build.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOcclusionBakeDataTest, "OcclusionCheck.OcclusionBakeData",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FOcclusionBakeDataTest::RunTest(const FString& Parameters)
{
	constexpr float Tolerance = UE_KINDA_SMALL_NUMBER;
	const FVector CellSize(100.0f, 100.0f, 100.0f);

	{
		// An asset that has never been baked reads as fully open rather than indexing an empty array.
		TStrongObjectPtr<UOcclusionBakeData> Data(NewObject<UOcclusionBakeData>());
		TestFalse(TEXT("a fresh asset is not a valid grid"), Data->IsValidGrid());
		TestEqual(TEXT("an unbaked asset reads fully open"), Data->SampleOpenFraction(FVector::ZeroVector), 1.0f, Tolerance);
	}

	{
		// BeginBake seeds every point as open, and only EndBake makes the grid readable.
		TStrongObjectPtr<UOcclusionBakeData> Data = MakeGrid(CellSize, FIntVector(2, 2, 2));
		TestEqual(TEXT("BeginBake allocates one sample per grid point"), Data->OpenFractionSamples.Num(), 8);
		TestFalse(TEXT("a grid is not valid until EndBake"), Data->IsValidGrid());

		Data->EndBake();
		TestTrue(TEXT("a baked grid is valid"), Data->IsValidGrid());
		TestEqual(TEXT("unwritten points default to fully open"), Data->SampleOpenFraction(FVector::ZeroVector), 1.0f, Tolerance);
	}

	{
		// The int32 overflow guard: a grid whose point count can't be represented by the flattened index
		// GridIndex() produces must be refused outright, not allocated at a wrapped size.
		TStrongObjectPtr<UOcclusionBakeData> Data = MakeGrid(CellSize, FIntVector(2048, 2048, 2048));
		TestEqual(TEXT("an oversized grid allocates nothing"), Data->OpenFractionSamples.Num(), 0);
		TestTrue(TEXT("an oversized grid reports zero dimensions"), Data->Dimensions == FIntVector(0, 0, 0));

		// Closing a bake that never allocated must neither validate nor set the flag: IsValidGrid() is
		// the signal AOcclusionBakeVolume::BakeOcclusion() checks for, and bIsBaked is what the bake
		// volume's debug preview and the details panel show, so the two must not disagree.
		Data->EndBake();
		TestFalse(TEXT("an oversized grid is not valid even after EndBake"), Data->IsValidGrid());
		TestFalse(TEXT("an oversized grid is not marked baked"), Data->bIsBaked);
	}

	{
		// A degenerate axis collapses the point count to zero and is refused the same way.
		TStrongObjectPtr<UOcclusionBakeData> Data = MakeGrid(CellSize, FIntVector(0, 4, 4));
		Data->EndBake();
		TestFalse(TEXT("a zero-width grid is not valid"), Data->IsValidGrid());
		TestFalse(TEXT("a zero-width grid is not marked baked"), Data->bIsBaked);
		TestEqual(TEXT("a zero-width grid reads fully open"), Data->SampleOpenFraction(FVector::ZeroVector), 1.0f, Tolerance);
	}

	{
		// WriteSample validates per axis, before flattening. On a 2x2x2 grid the coordinate
		// (Dimensions.X, 0, 0) flattens to index 2, which is the valid-but-wrong point (0, 1, 0); a check
		// that only asked IsValidIndex() would wave it through and silently corrupt that neighbour.
		TStrongObjectPtr<UOcclusionBakeData> Data = MakeGrid(CellSize, FIntVector(2, 2, 2));

		Data->WriteSample(FIntVector(2, 0, 0), 0.0f);
		TestEqual(TEXT("an out-of-range X does not spill into (0,1,0)"), Data->OpenFractionSamples[2], 1.0f, Tolerance);

		// Likewise (0, Dimensions.Y, 0) flattens to index 4, which is the point (0, 0, 1).
		Data->WriteSample(FIntVector(0, 2, 0), 0.0f);
		TestEqual(TEXT("an out-of-range Y does not spill into (0,0,1)"), Data->OpenFractionSamples[4], 1.0f, Tolerance);

		Data->WriteSample(FIntVector(-1, 0, 0), 0.0f);
		Data->WriteSample(FIntVector(0, 0, 2), 0.0f);
		TestFalse(TEXT("rejected writes leave every sample at the default"), Data->OpenFractionSamples.Contains(0.0f));

		// An in-range coordinate lands on exactly the point its axes name.
		Data->WriteSample(FIntVector(1, 0, 1), 0.25f);
		TestEqual(TEXT("an in-range write lands on X + Y*DimX + Z*DimX*DimY"), Data->OpenFractionSamples[1 + 0 * 2 + 1 * 4], 0.25f, Tolerance);
	}

	{
		// Trilinear interpolation, driven from one corner so each axis can be checked independently.
		TStrongObjectPtr<UOcclusionBakeData> Data = MakeGrid(CellSize, FIntVector(2, 2, 2));
		Data->WriteSample(FIntVector(0, 0, 0), 0.0f);
		Data->EndBake();

		TestEqual(TEXT("a grid point returns its own sample"), Data->SampleOpenFraction(FVector(0.0f, 0.0f, 0.0f)), 0.0f, Tolerance);
		TestEqual(TEXT("the neighbouring point is unaffected"), Data->SampleOpenFraction(FVector(100.0f, 0.0f, 0.0f)), 1.0f, Tolerance);

		// Halfway along each axis is the average of the two points it sits between.
		TestEqual(TEXT("midway along X interpolates"), Data->SampleOpenFraction(FVector(50.0f, 0.0f, 0.0f)), 0.5f, Tolerance);
		TestEqual(TEXT("midway along Y interpolates"), Data->SampleOpenFraction(FVector(0.0f, 50.0f, 0.0f)), 0.5f, Tolerance);
		TestEqual(TEXT("midway along Z interpolates"), Data->SampleOpenFraction(FVector(0.0f, 0.0f, 50.0f)), 0.5f, Tolerance);

		// Outside the grid the coordinate is clamped (flat edge extrapolation) rather than read past the
		// end of the array in either direction.
		TestEqual(TEXT("far below the grid clamps to the near corner"), Data->SampleOpenFraction(FVector(-10000.0f, -10000.0f, -10000.0f)), 0.0f, Tolerance);
		TestEqual(TEXT("far beyond the grid clamps to the far corner"), Data->SampleOpenFraction(FVector(10000.0f, 10000.0f, 10000.0f)), 1.0f, Tolerance);
	}

	{
		// A zero cell size is a legitimate degenerate bake (a single-point volume): the divide must be
		// skipped rather than producing a non-finite coordinate that then indexes the array.
		TStrongObjectPtr<UOcclusionBakeData> Data = MakeGrid(FVector::ZeroVector, FIntVector(2, 2, 2));
		Data->WriteSample(FIntVector(0, 0, 0), 0.0f);
		Data->EndBake();

		TestEqual(TEXT("a zero cell size collapses onto the origin point"), Data->SampleOpenFraction(FVector(500.0f, 500.0f, 500.0f)), 0.0f, Tolerance);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
