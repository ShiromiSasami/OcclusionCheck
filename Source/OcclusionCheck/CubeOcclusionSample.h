// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/**
 * Result of a cube occlusion sample, incrementally built up one face at a time by FCubeFaceAggregator.
 */
struct OCCLUSIONCHECK_API FCubeOcclusionSample
{
	/** Fraction of texels whose depth is >= SkyDistance (open sky / unoccluded), in [0, 1]. */
	float OpenFraction = 1.0f;

	/**
	 * Per-texel open/occluded visualization, laid out as an unfolded-cube "cross" in a 4-column x
	 * 3-row grid: Top above, Bottom below, and Left/Front/Right/Back across the middle row (in that
	 * order left to right). Unused corner cells are black. Green = open, red = occluded. Empty
	 * unless requested.
	 */
	TArray<FColor> MaskPixels;
	int32 MaskWidth = 0;
	int32 MaskHeight = 0;
};
