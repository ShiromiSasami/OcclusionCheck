// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "CubeDepth/CubeOcclusionSample.h"

/**
 * Shared per-face depth-cubemap reduction logic, used by FCubeFaceAggregator so both the synchronous
 * (FCubeDepthSyncReadback) and asynchronous (FCubeDepthAsyncReadback) readback paths agree on face
 * orientation and produce identical debug masks.
 */
class OCCLUSIONCHECK_API FCubeDepthFaceReduction
{
public:
	/**
	 * Reduces one face's raw depth texels into open/total texel counts, and optionally writes the
	 * face's open/occluded visualization into InOutSample's mask (assumed already sized and zeroed
	 * by the caller via MaskWidth/MaskHeight for the full 4x3 cross layout).
	 *
	 * @param DepthTexels     FaceSize x FaceSize depth values, row-major, R channel of SCS_SceneDepth capture.
	 * @param FaceSize        Width/height of the (square) face.
	 * @param FaceIndex       ECubeFace index (0=+X, 1=-X, 2=+Y, 3=-Y, 4=+Z, 5=-Z).
	 * @param SkyDistance     Distance in uu at or beyond which a depth sample counts as "open".
	 * @param bBuildMask      If true, writes into InOutSample.MaskPixels (which must already be sized).
	 * @param InOutSample     Receives mask pixels when bBuildMask is true.
	 * @param InOutOpenCount  Accumulates the number of open (>= SkyDistance) texels in this face.
	 * @param InOutTotalCount Accumulates the number of texels in this face (FaceSize * FaceSize).
	 */
	static void ReduceFace(
		const float* DepthTexels, int32 FaceSize, int32 FaceIndex,
		float SkyDistance, bool bBuildMask,
		FCubeOcclusionSample& InOutSample, int64& InOutOpenCount, int64& InOutTotalCount);
};
