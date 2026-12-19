// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#include "Bake/OcclusionBakeGrid.h"

namespace OcclusionBakeGrid
{
	FIntVector ComputeDimensions(const FVector& Extent, float Spacing)
	{
		const double SpacingD = Spacing > 0.0f ? Spacing : 1.0;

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
		const int64 PointCount = static_cast<int64>(Dimensions.X) * Dimensions.Y * Dimensions.Z;
		return static_cast<int32>(FMath::Min<int64>(PointCount, MAX_int32));
	}
}

FOcclusionBakeGridLayout FOcclusionBakeGridLayout::FromBounds(const FVector& Center, const FVector& Extent, float Spacing)
{
	FOcclusionBakeGridLayout Layout;
	Layout.Dimensions = OcclusionBakeGrid::ComputeDimensions(Extent, Spacing);
	Layout.CellSize = OcclusionBakeGrid::ComputeCellSize(Layout.Dimensions, Extent, Spacing);
	Layout.Origin = Center - Extent;
	return Layout;
}

int32 FOcclusionBakeGridLayout::PointCount() const
{
	return OcclusionBakeGrid::SaturatingPointCount(Dimensions);
}

FVector FOcclusionBakeGridLayout::PointLocation(const FIntVector& Coordinate) const
{
	return Origin + FVector(Coordinate.X * CellSize.X, Coordinate.Y * CellSize.Y, Coordinate.Z * CellSize.Z);
}

void FOcclusionBakeGridLayout::ForEachPoint(TFunctionRef<void(const FIntVector& Coordinate, const FVector& Location)> Visitor) const
{
	for (int32 Z = 0; Z < Dimensions.Z; ++Z)
	{
		for (int32 Y = 0; Y < Dimensions.Y; ++Y)
		{
			for (int32 X = 0; X < Dimensions.X; ++X)
			{
				const FIntVector Coordinate(X, Y, Z);
				Visitor(Coordinate, PointLocation(Coordinate));
			}
		}
	}
}
