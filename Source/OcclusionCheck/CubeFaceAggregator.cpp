// Copyright Epic Games, Inc. All Rights Reserved.

#include "CubeFaceAggregator.h"
#include "CubeDepthFaceReduction.h"

void FCubeFaceAggregator::EnsureInitialized(int32 FaceSize, bool bBuildMask)
{
	if (bBuildMask && Sample.MaskPixels.Num() == 0 && FaceSize > 0)
	{
		Sample.MaskWidth = FaceSize * 4;
		Sample.MaskHeight = FaceSize * 3;
		Sample.MaskPixels.SetNumZeroed(Sample.MaskWidth * Sample.MaskHeight);
	}

	if (!bCountsInitialized && FaceSize > 0)
	{
		// Treat every face as fully open until its first real result arrives, so the aggregate
		// doesn't falsely read as "fully enclosed" before all 6 faces have been sampled once.
		const int64 InitialTexelCount = static_cast<int64>(FaceSize) * FaceSize;
		for (int32 Face = 0; Face < 6; ++Face)
		{
			OpenCountPerFace[Face] = InitialTexelCount;
			TotalCountPerFace[Face] = InitialTexelCount;
		}
		bCountsInitialized = true;
	}
}

void FCubeFaceAggregator::SubmitFace(const float* DepthTexels, int32 FaceSize, int32 FaceIndex, float SkyDistance, bool bBuildMask)
{
	EnsureInitialized(FaceSize, bBuildMask);

	int64 FaceOpenCount = 0;
	int64 FaceTotalCount = 0;
	FCubeDepthFaceReduction::ReduceFace(DepthTexels, FaceSize, FaceIndex, SkyDistance, bBuildMask, Sample, FaceOpenCount, FaceTotalCount);

	OpenCountPerFace[FaceIndex] = FaceOpenCount;
	TotalCountPerFace[FaceIndex] = FaceTotalCount;

	int64 SumOpen = 0;
	int64 SumTotal = 0;
	for (int32 Face = 0; Face < 6; ++Face)
	{
		SumOpen += OpenCountPerFace[Face];
		SumTotal += TotalCountPerFace[Face];
	}
	Sample.OpenFraction = (SumTotal > 0) ? static_cast<float>(SumOpen) / static_cast<float>(SumTotal) : 1.0f;
}
