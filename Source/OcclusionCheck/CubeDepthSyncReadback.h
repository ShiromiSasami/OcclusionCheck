// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class UTextureRenderTarget2D;
class FCubeFaceAggregator;

/**
 * Blocking single-face readback, used when URuntimeOcclusionCheckComponent::bUseAsyncReadback is false.
 * Replaces the retired cube-based FCubeDepthReadback::Sample: reads back one
 * USceneCaptureComponent2D face's depth target and feeds it into a shared FCubeFaceAggregator, rather
 * than reading all 6 faces of a USceneCaptureComponentCube in one call.
 *
 * Game-thread only; ReadLinearColorPixels blocks until the GPU copy completes.
 */
class OCCLUSIONCHECK_API FCubeDepthSyncReadback
{
public:
	/**
	 * @param FaceTarget  The 2D render target most recently populated by CaptureScene() (format PF_R32_FLOAT).
	 * @param FaceIndex   ECubeFace index (0=+X, 1=-X, 2=+Y, 3=-Y, 4=+Z, 5=-Z) FaceTarget was captured for.
	 */
	static void SampleFace(UTextureRenderTarget2D* FaceTarget, int32 FaceIndex, float SkyDistance, bool bBuildMask, FCubeFaceAggregator& Aggregator);
};
