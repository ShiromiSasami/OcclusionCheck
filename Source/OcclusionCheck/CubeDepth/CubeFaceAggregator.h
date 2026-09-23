// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "CubeDepth/CubeOcclusionSample.h"

/**
 * Owns the running 6-face open/total texel counts and debug mask for a single FCubeOcclusionSample,
 * updated one face at a time via SubmitFace. Shared by both FCubeDepthSyncReadback (blocking, called
 * from the game thread) and FCubeDepthAsyncReadback (called from its render-thread reduce callback),
 * so the two readback paths don't duplicate aggregation logic and always agree on the result shape.
 *
 * Faces not yet submitted are treated as fully open, so an in-progress aggregate (e.g. before every
 * face has been sampled once after BeginPlay) doesn't falsely read as fully enclosed.
 */
class OCCLUSIONCHECK_API FCubeFaceAggregator
{
public:
	/**
	 * Reduces one face's raw depth texels into the running aggregate and recomputes OpenFraction.
	 * FaceIndex must be a valid ECubeFace index ([0, NumCubeFaces)); a face outside that range is
	 * rejected rather than written, since the per-face counts below are indexed by it directly.
	 */
	void SubmitFace(const float* DepthTexels, int32 FaceSize, int32 FaceIndex, float SkyDistance, bool bBuildMask);

	const FCubeOcclusionSample& GetSample() const { return Sample; }

private:
	void EnsureInitialized(int32 FaceSize, bool bBuildMask);

	FCubeOcclusionSample Sample;
	int64 OpenCountPerFace[NumCubeFaces] = {};
	int64 TotalCountPerFace[NumCubeFaces] = {};
	bool bCountsInitialized = false;

	// FaceSize the current counts and mask were built for. A submission at a different size resets
	// both instead of reusing buffers laid out for the old size.
	int32 CachedFaceSize = 0;
};
