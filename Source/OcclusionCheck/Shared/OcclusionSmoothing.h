// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/**
 * Shared occlusion-ratio smoothing/hysteresis step, used by all occlusion components so they don't
 * each duplicate the FInterpTo + threshold-hysteresis logic.
 */
struct OCCLUSIONCHECK_API FOcclusionSmoothing
{
	/**
	 * Interpolates InOutOcclusionRatio toward RawOcclusion and evaluates enclosed/open hysteresis
	 * against InOutIsEnclosed. Returns true if InOutIsEnclosed changed (caller should broadcast).
	 *
	 * The two thresholds are ordered internally, so passing them reversed still yields hysteresis (with
	 * the edges swapped) rather than collapsing into a single chattering threshold.
	 */
	static bool UpdateRatioAndEnclosure(float RawOcclusion, float SampleInterval, float SmoothingSpeed,
		float EnclosedThreshold, float OpenThreshold, float& InOutOcclusionRatio, bool& InOutIsEnclosed);
};
