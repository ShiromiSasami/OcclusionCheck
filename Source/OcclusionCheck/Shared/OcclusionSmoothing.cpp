// Copyright Epic Games, Inc. All Rights Reserved.

#include "Shared/OcclusionSmoothing.h"

bool FOcclusionSmoothing::UpdateRatioAndEnclosure(float RawOcclusion, float SampleInterval, float SmoothingSpeed,
	float EnclosedThreshold, float OpenThreshold, float& InOutOcclusionRatio, bool& InOutIsEnclosed)
{
	InOutOcclusionRatio = FMath::FInterpTo(InOutOcclusionRatio, RawOcclusion, SampleInterval, SmoothingSpeed);

	// The two thresholds are clamped to [0,1] independently by every caller, but nothing checks that the
	// enclosed edge sits above the open one. Ordering them here keeps the band well-formed: with the
	// values reversed the "hold the previous state" region between them vanishes and the test degenerates
	// into a single threshold, so bIsEnclosed chatters around it -- silently, since the raw properties
	// still look in range. Taking Max/Min preserves the intended edges for any sane configuration and
	// keeps a reversed one behaving as hysteresis rather than as no hysteresis at all.
	const float UpperEdge = FMath::Max(EnclosedThreshold, OpenThreshold);
	const float LowerEdge = FMath::Min(EnclosedThreshold, OpenThreshold);

	const bool bNewEnclosed = (InOutOcclusionRatio >= UpperEdge) ? true : (InOutOcclusionRatio <= LowerEdge ? false : InOutIsEnclosed);
	if (bNewEnclosed != InOutIsEnclosed)
	{
		InOutIsEnclosed = bNewEnclosed;
		return true;
	}

	return false;
}
