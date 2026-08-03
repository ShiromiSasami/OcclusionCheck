// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class UTextureRenderTargetCube;

/**
 * Result of a single 6-face depth cubemap readback.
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

/**
 * Stateless RHI readback helper: reduces a captured depth cubemap to an open-sky fraction, and
 * optionally a debug visualization mask. Owns no rendering resources itself; the caller
 * (CameraOcclusionComponent) is responsible for triggering the SceneCaptureComponentCube capture
 * before calling this.
 */
class OCCLUSIONCHECK_API FCubeDepthReadback
{
public:
	/**
	 * Reads back all 6 faces of DepthTarget (expected format PF_R32_FLOAT, populated via
	 * USceneCaptureComponentCube with CaptureSource = SCS_SceneDepth) and reduces them to the
	 * fraction of texels whose depth is >= SkyDistance, i.e. rays that hit nothing within range
	 * and are therefore treated as open sky / unoccluded.
	 *
	 * Blocking: flushes rendering commands before and after the RHI readback, since this is
	 * called from the game thread at a low, timer-driven sampling rate (not per-tick).
	 *
	 * @param DepthTarget   The cube render target most recently populated by CaptureScene().
	 * @param SkyDistance   Distance in uu at or beyond which a depth sample counts as "open".
	 * @param bBuildMask    If true, also fills in the returned sample's MaskPixels/MaskWidth/MaskHeight.
	 * @return              OpenFraction is 1.0 (fully open) if DepthTarget is null or not yet
	 *                       initialized with a valid RHI resource.
	 */
	static FCubeOcclusionSample Sample(UTextureRenderTargetCube* DepthTarget, float SkyDistance, bool bBuildMask);
};
