// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/**
 * Pure arithmetic for deciding where a bake places its sample points: how many points fit a given
 * volume extent at a given spacing, how far apart those points sit, and how many points a grid holds
 * in total. Split out of AOcclusionBakeVolume so this math can be exercised with no world, no actor,
 * and no brush -- SaturatingPointCount() below is exactly the part the "do not start a grid that can
 * never finish" cap in BakeOcclusion()/Tick() depends on, and it is worth being able to verify in
 * isolation.
 */
namespace OcclusionBakeGrid
{
	/**
	 * Number of sample points along each axis for a volume of the given half-extent and target spacing.
	 * Each axis dimension is always at least 1. Spacing <= 0 falls back to 1.0 uu. Because a large volume
	 * with a small spacing can drive the point count past int32, the rounding is done in double and
	 * clamped before the cast to int32 (FMath::RoundToInt on an out-of-range value is undefined).
	 */
	OCCLUSIONCHECK_API FIntVector ComputeDimensions(const FVector& Extent, float Spacing);

	/**
	 * Spacing between adjacent sample points along each axis. For an axis whose Dimensions is 2 or more,
	 * the spacing exactly divides 2 * Extent so the grid spans the volume bounds; for an axis with a
	 * single point, the spacing is FMath::Max(Spacing, 1.0f) instead.
	 *
	 * This 1.0f floor is asymmetric with ComputeDimensions()'s <= 0 fallback (which uses 1.0 uu, not
	 * FMath::Max(Spacing, 1.0f)) -- that mismatch is carried over unchanged from the original
	 * AOcclusionBakeVolume implementation. Whether to unify the two is tracked as open in TODO.md under
	 * "(要確認) ClampMin と実行時クランプで同じ下限値が二重管理されている件".
	 */
	OCCLUSIONCHECK_API FVector ComputeCellSize(const FIntVector& Dimensions, const FVector& Extent, float Spacing);

	/**
	 * Total point count for a grid of Dimensions, multiplied in 64-bit and saturated at MAX_int32 rather
	 * than wrapped. Every caller only compares the result against a cap (50,000 to bake, 5,000 to
	 * debug-draw), and a wrapped product could land under the cap and let BakeOcclusion() start a grid it
	 * can never finish.
	 */
	OCCLUSIONCHECK_API int32 SaturatingPointCount(const FIntVector& Dimensions);
}
