// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "OcclusionBakeData.generated.h"

/**
 * Stores a baked 3D grid of per-cell open-sky fractions (1 - occlusion), produced by
 * AOcclusionBakeVolume::BakeOcclusion and sampled at runtime via trilinear interpolation by
 * UBakedOcclusionCheckComponent. Grid cells never sampled during a bake default to 1.0 (fully open),
 * matching FCubeFaceAggregator's "unsampled = open" convention.
 */
UCLASS(BlueprintType)
class OCCLUSIONCHECK_API UOcclusionBakeData : public UDataAsset
{
	GENERATED_BODY()

public:
	/** World-space position of grid point (0,0,0): the min corner of the bake volume's bounds at bake time. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Occlusion|Bake")
	FVector GridOrigin = FVector::ZeroVector;

	/** World-space size of one grid cell along each axis. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Occlusion|Bake")
	FVector CellSize = FVector(100.0f, 100.0f, 100.0f);

	/** Number of grid points along each axis (a grid of DimX x DimY x DimZ points, not cells). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Occlusion|Bake")
	FIntVector Dimensions = FIntVector(1, 1, 1);

	/** Flattened as Index = X + Y*Dimensions.X + Z*Dimensions.X*Dimensions.Y. */
	UPROPERTY(VisibleAnywhere, Category="Occlusion|Bake")
	TArray<float> OpenFractionSamples;

	/** Set by EndBake() once a grid was actually written. Read it through IsValidGrid(), which also checks the data. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Occlusion|Bake")
	bool bIsBaked = false;

	/** When the last successful bake finished, for telling a stale asset from a fresh one. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Occlusion|Bake")
	FDateTime LastBakeTime;

	/** Trilinearly interpolates the open-sky fraction at WorldLocation. Returns 1.0 (fully open) if the grid isn't baked or WorldLocation is used with flat edge extrapolation outside the grid bounds. */
	UFUNCTION(BlueprintCallable, Category="Occlusion|Bake")
	float SampleOpenFraction(const FVector& WorldLocation) const;

	/**
	 * Whether this asset holds a grid that can actually be read: baked, positive dimensions, and a sample
	 * array whose length matches them. This is the gate every reader should ask -- bIsBaked alone only says
	 * a bake was closed, not that its data survived.
	 */
	bool IsValidGrid() const;

	// --- Writer API, called only by AOcclusionBakeVolume during a bake. ---

	/**
	 * Allocates the grid and seeds every point as fully open. A point count that cannot be addressed by the
	 * flattened int32 index is refused rather than wrapped: Dimensions is zeroed and nothing is allocated,
	 * so callers should compare Dimensions against what they asked for before starting a long sweep.
	 */
	void BeginBake(const FVector& InGridOrigin, const FVector& InCellSize, const FIntVector& InDimensions);

	/**
	 * Writes one sample. GridCoord is range-checked per axis before being flattened, because an
	 * out-of-range axis can otherwise fold onto a valid index belonging to a different cell; such a
	 * coordinate is dropped rather than corrupting a neighbour.
	 */
	void WriteSample(const FIntVector& GridCoord, float OpenFraction);

	/** Closes the bake and marks the asset baked -- unless BeginBake() never allocated, in which case the flag stays false. */
	void EndBake();

private:
	int32 GridIndex(const FIntVector& Coord) const;
};
