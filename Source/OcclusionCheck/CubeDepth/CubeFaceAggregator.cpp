// Copyright Epic Games, Inc. All Rights Reserved.

#include "CubeDepth/CubeFaceAggregator.h"
#include "CubeDepth/CubeDepthFaceReduction.h"

void FCubeFaceAggregator::EnsureInitialized(int32 FaceSize, bool bBuildMask)
{
	if (FaceSize <= 0)
	{
		return;
	}

	// A FaceSize change invalidates everything: the per-face counts are texel counts at the old size,
	// and the mask is laid out as a FaceSize*4 x FaceSize*3 cross. Sizing the mask only "when empty"
	// would leave ReduceFace writing cross cells computed from the *new* FaceSize into a buffer sized
	// for the old one, which is an out-of-bounds write rather than a visible failure. The cross
	// dimension formula itself now lives on FCubeOcclusionSample, so it stays in one place.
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
		// Treat every face as fully open until its first real result arrives, so the aggregate
		// doesn't falsely read as "fully enclosed" before all 6 faces have been sampled once.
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
	// Checked here rather than deeper down because this is the single entry point into the whole
	// aggregation path: the per-face counts below and every orientation table in
	// FCubeDepthFaceReduction::ReduceFace are indexed by FaceIndex with no bounds check of their own,
	// so an out-of-range face is a write past the end of a fixed-size member array. Rejected the way
	// UOcclusionBakeData::WriteSample rejects an out-of-range grid coordinate -- the aggregate keeps
	// its previous (or "unsampled = open") value for every face, which is what the readback paths
	// already fall back to when they skip a face.
	if (FaceIndex < 0 || FaceIndex >= NumCubeFaces)
	{
		return;
	}

	// Rejected for the same reason and in the same way as an out-of-range FaceIndex: the two counts
	// below are assigned unconditionally, so a face with no texels would replace its "unsampled = open"
	// seed with 0/0 and drop out of the aggregate entirely -- silently biasing OpenFraction toward
	// whatever the other five faces say, rather than reading as open. A negative FaceSize is worse than
	// useless: ReduceFace's TexelCount is FaceSize * FaceSize, so it squares back into a positive count
	// and reads DepthTexels for a face that has none.
	if (DepthTexels == nullptr || FaceSize <= 0)
	{
		return;
	}

	EnsureInitialized(FaceSize, bBuildMask);

	int64 FaceOpenCount = 0;
	int64 FaceTotalCount = 0;
	FCubeDepthFaceReduction::ReduceFace(DepthTexels, FaceSize, FaceIndex, SkyDistance, bBuildMask, Sample, FaceOpenCount, FaceTotalCount);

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
