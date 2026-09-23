// Copyright Epic Games, Inc. All Rights Reserved.

#include "Bake/OcclusionBakeGrid.h"

namespace OcclusionBakeGrid
{
	FIntVector ComputeDimensions(const FVector& Extent, float Spacing)
	{
		const double SpacingD = Spacing > 0.0f ? Spacing : 1.0;

		// A large volume with a small spacing can drive the point count past int32, and FMath::RoundToInt on
		// an out-of-range value is undefined, so the rounding is done in double and clamped before the cast.
		auto AxisDimension = [SpacingD](double AxisExtent) -> int32
		{
			const double Count = FMath::Floor(2.0 * AxisExtent / SpacingD + 0.5) + 1.0;
			return static_cast<int32>(FMath::Clamp(Count, 1.0, static_cast<double>(MAX_int32)));
		};

		FIntVector Dimensions;
		Dimensions.X = AxisDimension(Extent.X);
		Dimensions.Y = AxisDimension(Extent.Y);
		Dimensions.Z = AxisDimension(Extent.Z);
		return Dimensions;
	}

	FVector ComputeCellSize(const FIntVector& Dimensions, const FVector& Extent, float Spacing)
	{
		FVector CellSize;
		CellSize.X = Dimensions.X > 1 ? (2.0f * Extent.X / (Dimensions.X - 1)) : FMath::Max(Spacing, 1.0f);
		CellSize.Y = Dimensions.Y > 1 ? (2.0f * Extent.Y / (Dimensions.Y - 1)) : FMath::Max(Spacing, 1.0f);
		CellSize.Z = Dimensions.Z > 1 ? (2.0f * Extent.Z / (Dimensions.Z - 1)) : FMath::Max(Spacing, 1.0f);
		return CellSize;
	}

	int32 SaturatingPointCount(const FIntVector& Dimensions)
	{
		// Multiplied as int64 and saturated rather than wrapped: every caller only compares the result
		// against a cap (50,000 to bake, 5,000 to debug-draw), and a wrapped product could land under the
		// cap and let BakeOcclusion() start a grid it can never finish.
		const int64 PointCount = static_cast<int64>(Dimensions.X) * Dimensions.Y * Dimensions.Z;
		return static_cast<int32>(FMath::Min<int64>(PointCount, MAX_int32));
	}
}
