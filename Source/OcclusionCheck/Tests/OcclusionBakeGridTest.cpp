// Copyright Epic Games, Inc. All Rights Reserved.

#include "Bake/OcclusionBakeGrid.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

/**
 * Covers OcclusionBakeGrid::ComputeDimensions, ComputeCellSize, and SaturatingPointCount. These
 * functions decide how many sample points a bake allocates. If the int32 saturation in
 * SaturatingPointCount (or the equivalent clamp inside ComputeDimensions) were ever broken, the
 * build would still compile and small volumes would still bake correctly, so the regression would
 * only surface as a huge, overflowed-to-negative point count silently wrapping back into a positive
 * but wrong number -- in practice, a bake that starts on a grid that slipped past the upper bound
 * check and then never finishes.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOcclusionBakeGridTest, "OcclusionCheck.OcclusionBakeGrid",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FOcclusionBakeGridTest::RunTest(const FString& Parameters)
{
	{
		// A normal, well within range product is returned as-is.
		const int32 Result = OcclusionBakeGrid::SaturatingPointCount(FIntVector(3, 4, 5));
		TestEqual(TEXT("a small point count is the plain product"), Result, 60);
	}

	{
		// The raw int32 product of (46341, 46341, 1) is 2147488281, which overflows int32 and would
		// wrap to a negative number if computed without a wider accumulator. The saturating version
		// must clamp to MAX_int32 instead.
		const int32 Result = OcclusionBakeGrid::SaturatingPointCount(FIntVector(46341, 46341, 1));
		TestEqual(TEXT("a point count past int32 saturates instead of wrapping negative"), Result, MAX_int32);
		TestTrue(TEXT("the saturated point count is positive, not a wrapped negative value"), Result > 0);
	}

	{
		// All three axes at MAX_int32 saturates the same way.
		const int32 Result = OcclusionBakeGrid::SaturatingPointCount(FIntVector(MAX_int32, MAX_int32, MAX_int32));
		TestEqual(TEXT("three MAX_int32 axes saturate to MAX_int32"), Result, MAX_int32);
	}

	{
		// Degenerate dimensions: a zero axis yields zero points, and the minimal (1,1,1) grid yields
		// exactly one point.
		TestEqual(TEXT("a zero-sized axis yields zero points"), OcclusionBakeGrid::SaturatingPointCount(FIntVector(0, 10, 10)), 0);
		TestEqual(TEXT("the minimal grid yields exactly one point"), OcclusionBakeGrid::SaturatingPointCount(FIntVector(1, 1, 1)), 1);
	}

	{
		// A spacing that evenly divides the extent gives the textbook 2*Extent/Spacing + 1 per axis.
		const FIntVector Result = OcclusionBakeGrid::ComputeDimensions(FVector(100.0, 100.0, 100.0), 100.0f);
		TestEqual(TEXT("an evenly divisible extent gives 3 points on X"), Result.X, 3);
		TestEqual(TEXT("an evenly divisible extent gives 3 points on Y"), Result.Y, 3);
		TestEqual(TEXT("an evenly divisible extent gives 3 points on Z"), Result.Z, 3);
	}

	{
		// Each axis is computed independently from an asymmetric extent.
		const FIntVector Result = OcclusionBakeGrid::ComputeDimensions(FVector(100.0, 50.0, 0.0), 100.0f);
		TestEqual(TEXT("asymmetric extent: X axis dimension"), Result.X, 3);
		TestEqual(TEXT("asymmetric extent: Y axis dimension"), Result.Y, 2);
		TestEqual(TEXT("asymmetric extent: Z axis dimension"), Result.Z, 1);
	}

	{
		// A zero extent still produces one point per axis rather than zero.
		const FIntVector Result = OcclusionBakeGrid::ComputeDimensions(FVector::ZeroVector, 100.0f);
		TestEqual(TEXT("zero extent yields a single point on X"), Result.X, 1);
		TestEqual(TEXT("zero extent yields a single point on Y"), Result.Y, 1);
		TestEqual(TEXT("zero extent yields a single point on Z"), Result.Z, 1);
	}

	{
		// A non-positive spacing falls back to a spacing of 1, so zero and negative spacings must
		// reproduce exactly what an explicit spacing of 1 would give.
		const FVector Extent(100.0, 100.0, 100.0);
		const FIntVector Fallback = OcclusionBakeGrid::ComputeDimensions(Extent, 1.0f);
		const FIntVector ZeroSpacing = OcclusionBakeGrid::ComputeDimensions(Extent, 0.0f);
		const FIntVector NegativeSpacing = OcclusionBakeGrid::ComputeDimensions(Extent, -5.0f);
		TestEqual(TEXT("zero spacing falls back to the same X dimension as spacing 1"), ZeroSpacing.X, Fallback.X);
		TestEqual(TEXT("zero spacing falls back to the same Y dimension as spacing 1"), ZeroSpacing.Y, Fallback.Y);
		TestEqual(TEXT("zero spacing falls back to the same Z dimension as spacing 1"), ZeroSpacing.Z, Fallback.Z);
		TestEqual(TEXT("negative spacing falls back to the same X dimension as spacing 1"), NegativeSpacing.X, Fallback.X);
		TestEqual(TEXT("negative spacing falls back to the same Y dimension as spacing 1"), NegativeSpacing.Y, Fallback.Y);
		TestEqual(TEXT("negative spacing falls back to the same Z dimension as spacing 1"), NegativeSpacing.Z, Fallback.Z);
	}

	{
		// A huge extent with a small spacing must clamp to MAX_int32 rather than overflow into an
		// undefined or negative result on the way there.
		const FIntVector Result = OcclusionBakeGrid::ComputeDimensions(FVector(1.0e12, 1.0, 1.0), 1.0f);
		TestEqual(TEXT("an extent that would overflow int32 clamps to MAX_int32"), Result.X, MAX_int32);
		TestTrue(TEXT("the clamped dimension is positive, not a wrapped negative value"), Result.X > 0);
	}

	{
		// With two or more points on an axis, the cell size exactly spans 2*Extent across (Dimensions - 1) steps.
		const FVector Result = OcclusionBakeGrid::ComputeCellSize(FIntVector(3, 3, 3), FVector(100.0, 100.0, 100.0), 100.0f);
		TestEqual(TEXT("cell size spans the extent on X"), Result.X, 100.0, UE_DOUBLE_KINDA_SMALL_NUMBER);
		TestEqual(TEXT("cell size spans the extent on Y"), Result.Y, 100.0, UE_DOUBLE_KINDA_SMALL_NUMBER);
		TestEqual(TEXT("cell size spans the extent on Z"), Result.Z, 100.0, UE_DOUBLE_KINDA_SMALL_NUMBER);
	}

	{
		// A single-point axis has no span to divide by, so it falls back to the spacing instead.
		const FVector Result = OcclusionBakeGrid::ComputeCellSize(FIntVector(1, 1, 1), FVector(50.0, 50.0, 50.0), 200.0f);
		TestEqual(TEXT("a single-point axis uses the spacing on X"), Result.X, 200.0, UE_DOUBLE_KINDA_SMALL_NUMBER);
		TestEqual(TEXT("a single-point axis uses the spacing on Y"), Result.Y, 200.0, UE_DOUBLE_KINDA_SMALL_NUMBER);
		TestEqual(TEXT("a single-point axis uses the spacing on Z"), Result.Z, 200.0, UE_DOUBLE_KINDA_SMALL_NUMBER);
	}

	{
		// A single-point axis with a spacing below 1 still clamps its cell size up to 1.
		const FVector Result = OcclusionBakeGrid::ComputeCellSize(FIntVector(1, 1, 1), FVector(50.0, 50.0, 50.0), 0.25f);
		TestEqual(TEXT("a single-point axis with sub-1 spacing clamps to 1 on X"), Result.X, 1.0, UE_DOUBLE_KINDA_SMALL_NUMBER);
		TestEqual(TEXT("a single-point axis with sub-1 spacing clamps to 1 on Y"), Result.Y, 1.0, UE_DOUBLE_KINDA_SMALL_NUMBER);
		TestEqual(TEXT("a single-point axis with sub-1 spacing clamps to 1 on Z"), Result.Z, 1.0, UE_DOUBLE_KINDA_SMALL_NUMBER);
	}

	{
		// Axes are handled independently: a single-point Y axis takes the spacing fallback while the
		// multi-point X and Z axes still span the extent.
		const FVector Result = OcclusionBakeGrid::ComputeCellSize(FIntVector(3, 1, 3), FVector(100.0, 100.0, 100.0), 50.0f);
		TestEqual(TEXT("independent axes: X still spans the extent"), Result.X, 100.0, UE_DOUBLE_KINDA_SMALL_NUMBER);
		TestEqual(TEXT("independent axes: Y falls back to the spacing"), Result.Y, 50.0, UE_DOUBLE_KINDA_SMALL_NUMBER);
		TestEqual(TEXT("independent axes: Z still spans the extent"), Result.Z, 100.0, UE_DOUBLE_KINDA_SMALL_NUMBER);
	}

	{
		// The two functions must cooperate: feeding ComputeDimensions' output into ComputeCellSize and
		// walking (Dimensions - 1) steps of that cell size must exactly cover 2*Extent, i.e. the grid
		// spans the whole requested volume with no gap or overshoot.
		const FVector Extent(100.0, 100.0, 100.0);
		const float Spacing = 100.0f;
		const FIntVector Dimensions = OcclusionBakeGrid::ComputeDimensions(Extent, Spacing);
		const FVector CellSize = OcclusionBakeGrid::ComputeCellSize(Dimensions, Extent, Spacing);
		const FVector Span(
			(Dimensions.X - 1) * CellSize.X,
			(Dimensions.Y - 1) * CellSize.Y,
			(Dimensions.Z - 1) * CellSize.Z);
		TestEqual(TEXT("the grid spans the full extent on X"), Span.X, 2.0 * Extent.X, UE_DOUBLE_KINDA_SMALL_NUMBER);
		TestEqual(TEXT("the grid spans the full extent on Y"), Span.Y, 2.0 * Extent.Y, UE_DOUBLE_KINDA_SMALL_NUMBER);
		TestEqual(TEXT("the grid spans the full extent on Z"), Span.Z, 2.0 * Extent.Z, UE_DOUBLE_KINDA_SMALL_NUMBER);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
