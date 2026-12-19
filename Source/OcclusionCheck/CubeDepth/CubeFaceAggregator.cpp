// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#include "CubeDepth/CubeFaceAggregator.h"
#include "CubeDepth/CubeFaceDepth.h"

void FCubeFaceAggregator::EnsureInitialized(int32 FaceSize, bool bBuildMask)
{
	const bool bFaceSizeChanged = (CachedFaceSize != FaceSize);
	if (bFaceSizeChanged)
	{
		CachedFaceSize = FaceSize;
		bCountsInitialized = false;
		Sample.ResetMask();
	}

	if (bBuildMask && Sample.MaskPixels.Num() == 0)
	{
		Sample.AllocateMask(FaceSize);
	}

	if (!bCountsInitialized)
	{
		const int64 InitialTexelCount = static_cast<int64>(FaceSize) * FaceSize;
		for (int32 Face = 0; Face < NumCubeFaces; ++Face)
		{
			OpenCountPerFace[Face] = InitialTexelCount;
			TotalCountPerFace[Face] = InitialTexelCount;
		}
		bCountsInitialized = true;
	}
}

void FCubeFaceAggregator::SubmitFace(const float* DepthTexels, int32 FaceSize, int32 FaceIndex, float SkyDistance, bool bBuildMask)
{
	if (FaceIndex < 0 || FaceIndex >= NumCubeFaces)
	{
		return;
	}

	if (DepthTexels == nullptr || FaceSize <= 0)
	{
		return;
	}

	EnsureInitialized(FaceSize, bBuildMask);

	int64 FaceOpenCount = 0;
	int64 FaceTotalCount = 0;
	FCubeFaceDepth::CountOpen(DepthTexels, FaceSize, SkyDistance, FaceOpenCount, FaceTotalCount);
	if (bBuildMask)
	{
		FCubeFaceDepth::UpdateDebugMaskFace(DepthTexels, FaceSize, FaceIndex, SkyDistance, Sample);
	}

	OpenCountPerFace[FaceIndex] = FaceOpenCount;
	TotalCountPerFace[FaceIndex] = FaceTotalCount;

	int64 SumOpen = 0;
	int64 SumTotal = 0;
	for (int32 Face = 0; Face < NumCubeFaces; ++Face)
	{
		SumOpen += OpenCountPerFace[Face];
		SumTotal += TotalCountPerFace[Face];
	}
	Sample.OpenFraction = (SumTotal > 0) ? static_cast<float>(SumOpen) / static_cast<float>(SumTotal) : 1.0f;
}
