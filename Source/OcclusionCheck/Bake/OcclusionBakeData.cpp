// Copyright Epic Games, Inc. All Rights Reserved.

#include "Bake/OcclusionBakeData.h"

namespace
{
	// Dimensions is serialized into the asset, so the point count is computed in 64-bit rather than
	// trusting it to fit: a wrapped int32 product could match OpenFractionSamples.Num() by accident and
	// let IsValidGrid() pass a grid whose flattened indices run past the end of that array.
	int64 ComputeGridPointCount(const FIntVector& Dimensions)
	{
		return static_cast<int64>(Dimensions.X) * Dimensions.Y * Dimensions.Z;
	}
}

bool UOcclusionBakeData::IsValidGrid() const
{
	return bIsBaked && Dimensions.X > 0 && Dimensions.Y > 0 && Dimensions.Z > 0
		&& OpenFractionSamples.Num() == ComputeGridPointCount(Dimensions);
}

int32 UOcclusionBakeData::GridIndex(const FIntVector& Coord) const
{
	return Coord.X + Coord.Y * Dimensions.X + Coord.Z * Dimensions.X * Dimensions.Y;
}

float UOcclusionBakeData::SampleOpenFraction(const FVector& WorldLocation) const
{
	if (!IsValidGrid())
	{
		return 1.0f;
	}

	const int32 Dims[3] = { Dimensions.X, Dimensions.Y, Dimensions.Z };
	float GridCoords[3];
	for (int32 Axis = 0; Axis < 3; ++Axis)
	{
		const float Cell = CellSize[Axis];
		const float Offset = WorldLocation[Axis] - GridOrigin[Axis];
		const float Raw = FMath::IsNearlyZero(Cell) ? 0.0f : (Offset / Cell);
		GridCoords[Axis] = FMath::Clamp(Raw, 0.0f, static_cast<float>(Dims[Axis] - 1));
	}

	const int32 X0 = FMath::FloorToInt(GridCoords[0]);
	const int32 Y0 = FMath::FloorToInt(GridCoords[1]);
	const int32 Z0 = FMath::FloorToInt(GridCoords[2]);
	const int32 X1 = FMath::Min(X0 + 1, Dims[0] - 1);
	const int32 Y1 = FMath::Min(Y0 + 1, Dims[1] - 1);
	const int32 Z1 = FMath::Min(Z0 + 1, Dims[2] - 1);
	const float Tx = GridCoords[0] - X0;
	const float Ty = GridCoords[1] - Y0;
	const float Tz = GridCoords[2] - Z0;

	auto Sample = [this](int32 X, int32 Y, int32 Z) { return OpenFractionSamples[GridIndex(FIntVector(X, Y, Z))]; };

	const float C00 = FMath::Lerp(Sample(X0, Y0, Z0), Sample(X1, Y0, Z0), Tx);
	const float C10 = FMath::Lerp(Sample(X0, Y1, Z0), Sample(X1, Y1, Z0), Tx);
	const float C01 = FMath::Lerp(Sample(X0, Y0, Z1), Sample(X1, Y0, Z1), Tx);
	const float C11 = FMath::Lerp(Sample(X0, Y1, Z1), Sample(X1, Y1, Z1), Tx);

	const float C0 = FMath::Lerp(C00, C10, Ty);
	const float C1 = FMath::Lerp(C01, C11, Ty);

	return FMath::Lerp(C0, C1, Tz);
}

void UOcclusionBakeData::BeginBake(const FVector& InGridOrigin, const FVector& InCellSize, const FIntVector& InDimensions)
{
	GridOrigin = InGridOrigin;
	CellSize = InCellSize;
	Dimensions = InDimensions;
	bIsBaked = false;

	// Refuses to allocate rather than wrapping: a grid this large can't be represented by the flattened
	// int32 index GridIndex() produces, so writing it would corrupt the asset instead of failing loudly.
	const int64 PointCount = ComputeGridPointCount(Dimensions);
	if (PointCount <= 0 || PointCount > MAX_int32)
	{
		Dimensions = FIntVector(0, 0, 0);
		OpenFractionSamples.Empty();
		return;
	}

	OpenFractionSamples.Init(1.0f, static_cast<int32>(PointCount));
}

void UOcclusionBakeData::WriteSample(const FIntVector& GridCoord, float OpenFraction)
{
	// Checked per axis before flattening, not after: GridIndex() folds the three coordinates into one
	// number, so an out-of-range axis can still land on a valid array index belonging to a different
	// cell -- (Dimensions.X, 0, 0) flattens to the first cell of the next row -- and IsValidIndex()
	// would wave it through, silently corrupting a neighbouring sample.
	const bool bCoordInRange =
		GridCoord.X >= 0 && GridCoord.X < Dimensions.X &&
		GridCoord.Y >= 0 && GridCoord.Y < Dimensions.Y &&
		GridCoord.Z >= 0 && GridCoord.Z < Dimensions.Z;

	if (!bCoordInRange)
	{
		return;
	}

	const int32 Index = GridIndex(GridCoord);
	if (OpenFractionSamples.IsValidIndex(Index))
	{
		OpenFractionSamples[Index] = OpenFraction;
	}
}

void UOcclusionBakeData::EndBake()
{
	// BeginBake reports a refused allocation by zeroing Dimensions and emptying the samples, so closing
	// a bake that never started would leave the flag claiming a result that does not exist. IsValidGrid()
	// would still reject it, but bIsBaked is serialized and shown in the details panel, and the bake
	// volume's debug preview reads the asset through it -- a flag that lies is worth not setting.
	if (ComputeGridPointCount(Dimensions) <= 0 || OpenFractionSamples.Num() == 0)
	{
		return;
	}

	bIsBaked = true;
	LastBakeTime = FDateTime::Now();
	MarkPackageDirty();
}
