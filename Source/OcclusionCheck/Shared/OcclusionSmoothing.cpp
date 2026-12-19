// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#include "Shared/OcclusionSmoothing.h"

bool FOcclusionSmoothing::UpdateRatioAndEnclosure(float RawOcclusion, float SampleInterval, float SmoothingSpeed,
	float EnclosedThreshold, float OpenThreshold, float& InOutOcclusionRatio, bool& InOutIsEnclosed)
{
	InOutOcclusionRatio = FMath::FInterpTo(InOutOcclusionRatio, RawOcclusion, SampleInterval, SmoothingSpeed);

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
