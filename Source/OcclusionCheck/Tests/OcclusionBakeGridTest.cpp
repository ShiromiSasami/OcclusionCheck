// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#include "Bake/OcclusionBakeGrid.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

/** グリッド点数・寸法・セルサイズの計算とオーバーフロー防御を確認する。 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOcclusionBakeGridTest, "OcclusionCheck.OcclusionBakeGrid",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FOcclusionBakeGridTest::RunTest(const FString& Parameters)
{
	{
		const int32 Result = OcclusionBakeGrid::SaturatingPointCount(FIntVector(3, 4, 5));
		TestEqual(TEXT("a small point count is the plain product"), Result, 60);
	}

	{
		const int32 Result = OcclusionBakeGrid::SaturatingPointCount(FIntVector(46341, 46341, 1));
		TestEqual(TEXT("a point count past int32 saturates instead of wrapping negative"), Result, MAX_int32);
		TestTrue(TEXT("the saturated point count is positive, not a wrapped negative value"), Result > 0);
	}

	{
		const int32 Result = OcclusionBakeGrid::SaturatingPointCount(FIntVector(MAX_int32, MAX_int32, MAX_int32));
		TestEqual(TEXT("three MAX_int32 axes saturate to MAX_int32"), Result, MAX_int32);
	}

	{
		TestEqual(TEXT("a zero-sized axis yields zero points"), OcclusionBakeGrid::SaturatingPointCount(FIntVector(0, 10, 10)), 0);
		TestEqual(TEXT("the minimal grid yields exactly one point"), OcclusionBakeGrid::SaturatingPointCount(FIntVector(1, 1, 1)), 1);
	}

	{
		const FIntVector Result = OcclusionBakeGrid::ComputeDimensions(FVector(100.0, 100.0, 100.0), 100.0f);
		TestEqual(TEXT("an evenly divisible extent gives 3 points on X"), Result.X, 3);
		TestEqual(TEXT("an evenly divisible extent gives 3 points on Y"), Result.Y, 3);
		TestEqual(TEXT("an evenly divisible extent gives 3 points on Z"), Result.Z, 3);
	}

	{
		const FIntVector Result = OcclusionBakeGrid::ComputeDimensions(FVector(100.0, 50.0, 0.0), 100.0f);
		TestEqual(TEXT("asymmetric extent: X axis dimension"), Result.X, 3);
		TestEqual(TEXT("asymmetric extent: Y axis dimension"), Result.Y, 2);
		TestEqual(TEXT("asymmetric extent: Z axis dimension"), Result.Z, 1);
	}

	{
		const FIntVector Result = OcclusionBakeGrid::ComputeDimensions(FVector::ZeroVector, 100.0f);
		TestEqual(TEXT("zero extent yields a single point on X"), Result.X, 1);
		TestEqual(TEXT("zero extent yields a single point on Y"), Result.Y, 1);
		TestEqual(TEXT("zero extent yields a single point on Z"), Result.Z, 1);
	}

	{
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
		const FIntVector Result = OcclusionBakeGrid::ComputeDimensions(FVector(1.0e12, 1.0, 1.0), 1.0f);
		TestEqual(TEXT("an extent that would overflow int32 clamps to MAX_int32"), Result.X, MAX_int32);
		TestTrue(TEXT("the clamped dimension is positive, not a wrapped negative value"), Result.X > 0);
	}

	{
		const FVector Result = OcclusionBakeGrid::ComputeCellSize(FIntVector(3, 3, 3), FVector(100.0, 100.0, 100.0), 100.0f);
		TestEqual(TEXT("cell size spans the extent on X"), Result.X, 100.0, UE_DOUBLE_KINDA_SMALL_NUMBER);
		TestEqual(TEXT("cell size spans the extent on Y"), Result.Y, 100.0, UE_DOUBLE_KINDA_SMALL_NUMBER);
		TestEqual(TEXT("cell size spans the extent on Z"), Result.Z, 100.0, UE_DOUBLE_KINDA_SMALL_NUMBER);
	}

	{
		const FVector Result = OcclusionBakeGrid::ComputeCellSize(FIntVector(1, 1, 1), FVector(50.0, 50.0, 50.0), 200.0f);
		TestEqual(TEXT("a single-point axis uses the spacing on X"), Result.X, 200.0, UE_DOUBLE_KINDA_SMALL_NUMBER);
		TestEqual(TEXT("a single-point axis uses the spacing on Y"), Result.Y, 200.0, UE_DOUBLE_KINDA_SMALL_NUMBER);
		TestEqual(TEXT("a single-point axis uses the spacing on Z"), Result.Z, 200.0, UE_DOUBLE_KINDA_SMALL_NUMBER);
	}

	{
		const FVector Result = OcclusionBakeGrid::ComputeCellSize(FIntVector(1, 1, 1), FVector(50.0, 50.0, 50.0), 0.25f);
		TestEqual(TEXT("a single-point axis with sub-1 spacing clamps to 1 on X"), Result.X, 1.0, UE_DOUBLE_KINDA_SMALL_NUMBER);
		TestEqual(TEXT("a single-point axis with sub-1 spacing clamps to 1 on Y"), Result.Y, 1.0, UE_DOUBLE_KINDA_SMALL_NUMBER);
		TestEqual(TEXT("a single-point axis with sub-1 spacing clamps to 1 on Z"), Result.Z, 1.0, UE_DOUBLE_KINDA_SMALL_NUMBER);
	}

	{
		const FVector Result = OcclusionBakeGrid::ComputeCellSize(FIntVector(3, 1, 3), FVector(100.0, 100.0, 100.0), 50.0f);
		TestEqual(TEXT("independent axes: X still spans the extent"), Result.X, 100.0, UE_DOUBLE_KINDA_SMALL_NUMBER);
		TestEqual(TEXT("independent axes: Y falls back to the spacing"), Result.Y, 50.0, UE_DOUBLE_KINDA_SMALL_NUMBER);
		TestEqual(TEXT("independent axes: Z still spans the extent"), Result.Z, 100.0, UE_DOUBLE_KINDA_SMALL_NUMBER);
	}

	{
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

	{
		const FVector Center(500.0, -200.0, 50.0);
		const FVector Extent(100.0, 100.0, 100.0);
		const FOcclusionBakeGridLayout Layout = FOcclusionBakeGridLayout::FromBounds(Center, Extent, 100.0f);

		TestEqual(TEXT("the layout origin is the minimum corner of the bounds"), Layout.Origin, Center - Extent, UE_KINDA_SMALL_NUMBER);
		TestEqual(TEXT("the layout point count matches the dimensions product"), Layout.PointCount(), 27);

		TestEqual(TEXT("the first grid point sits on the origin"), Layout.PointLocation(FIntVector::ZeroValue), Layout.Origin, UE_KINDA_SMALL_NUMBER);
		TestEqual(TEXT("the last grid point sits on the maximum corner"),
			Layout.PointLocation(Layout.Dimensions - FIntVector(1, 1, 1)), Center + Extent, UE_KINDA_SMALL_NUMBER);
	}

	{
		const FOcclusionBakeGridLayout Layout = FOcclusionBakeGridLayout::FromBounds(FVector::ZeroVector, FVector(100.0, 50.0, 0.0), 100.0f);

		TArray<FIntVector> Visited;
		Layout.ForEachPoint([&Visited](const FIntVector& Coordinate, const FVector& Location)
		{
			Visited.Add(Coordinate);
		});

		TestEqual(TEXT("ForEachPoint visits exactly PointCount() points"), Visited.Num(), Layout.PointCount());

		TSet<FIntVector> Unique(Visited);
		TestEqual(TEXT("ForEachPoint visits no coordinate twice"), Unique.Num(), Visited.Num());

		bool bZMajorOrder = true;
		for (int32 Index = 1; Index < Visited.Num(); ++Index)
		{
			const FIntVector& Previous = Visited[Index - 1];
			const FIntVector& Current = Visited[Index];
			const int64 PreviousRank = (static_cast<int64>(Previous.Z) * Layout.Dimensions.Y + Previous.Y) * Layout.Dimensions.X + Previous.X;
			const int64 CurrentRank = (static_cast<int64>(Current.Z) * Layout.Dimensions.Y + Current.Y) * Layout.Dimensions.X + Current.X;
			if (CurrentRank != PreviousRank + 1)
			{
				bZMajorOrder = false;
				break;
			}
		}
		TestTrue(TEXT("ForEachPoint walks Z then Y then X, the order WriteSample is written in"), bZMajorOrder);

		TestEqual(TEXT("ForEachPoint reports the location PointLocation would give"),
			Layout.PointLocation(Visited.Last()), Layout.PointLocation(Layout.Dimensions - FIntVector(1, 1, 1)), UE_KINDA_SMALL_NUMBER);
	}

	{
		const FOcclusionBakeGridLayout Layout = FOcclusionBakeGridLayout::FromBounds(FVector(10.0, 20.0, 30.0), FVector::ZeroVector, 200.0f);

		TestEqual(TEXT("a zero extent yields a single point"), Layout.PointCount(), 1);
		TestEqual(TEXT("a single-point grid places that point on the origin, not on the spacing fallback"),
			Layout.PointLocation(FIntVector::ZeroValue), Layout.Origin, UE_KINDA_SMALL_NUMBER);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
