// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/**
 * Generates the set of directions UTraceOcclusionCheckComponent traces along. Split out from the
 * component and the sampler so the "where do we look" decision is one testable place, independent of
 * how the traces are issued.
 */
struct OCCLUSIONCHECK_API FSphereTraceDirections
{
	/**
	 * Fills OutDirections with NumDirections unit vectors spread near-uniformly over the whole sphere.
	 *
	 * Uses the Fibonacci (golden-angle) sphere: Z is stepped linearly across [-1, 1] while the azimuth
	 * advances by the golden angle PI * (3 - sqrt(5)) each sample. Unlike a latitude/longitude grid,
	 * which bunches samples at the poles and would over-weight straight up and straight down, this
	 * stays even for any NumDirections, so the blocked-trace fraction is an unbiased occlusion estimate.
	 */
	static void Generate(int32 NumDirections, TArray<FVector>& OutDirections);
};
