// Copyright Epic Games, Inc. All Rights Reserved.

#include "CubeDepth/CubeDepthSyncReadback.h"
#include "CubeDepth/CubeFaceAggregator.h"
#include "Engine/TextureRenderTarget2D.h"
#include "TextureResource.h"

void FCubeDepthSyncReadback::SampleFace(UTextureRenderTarget2D* FaceTarget, int32 FaceIndex, float SkyDistance, bool bBuildMask, FCubeFaceAggregator& Aggregator)
{
	if (FaceTarget == nullptr)
	{
		return;
	}

	FTextureRenderTargetResource* RTResource = FaceTarget->GameThread_GetRenderTargetResource();
	if (RTResource == nullptr)
	{
		return;
	}

	TArray<FLinearColor> FaceDepth;
	// RCM_MinMax reads raw values without remapping to [0,1], required for world-unit depth.
	RTResource->ReadLinearColorPixels(FaceDepth, FReadSurfaceDataFlags(RCM_MinMax));

	// FaceSize is derived from the readback rather than from the render target, so verify it really is
	// square before handing it to ReduceFace: that reads FaceSize * FaceSize floats, and a rounded-up
	// FaceSize (7 texels -> 3 -> 9 reads) would run past the end of FaceDepth. Skipping the face leaves
	// the aggregator's "unsampled = open" seed in place, which is the documented safe default.
	const int32 FaceSize = FMath::RoundToInt(FMath::Sqrt(static_cast<float>(FaceDepth.Num())));
	if (!ensureMsgf(FaceSize > 0 && FaceSize * FaceSize == FaceDepth.Num(),
		TEXT("CubeDepthSyncReadback: expected a square face, got %d texels; skipping face %d."), FaceDepth.Num(), FaceIndex))
	{
		return;
	}

	TArray<float> FaceDepthValues;
	FaceDepthValues.Reserve(FaceDepth.Num());
	for (const FLinearColor& Texel : FaceDepth)
	{
		FaceDepthValues.Add(Texel.R);
	}

	Aggregator.SubmitFace(FaceDepthValues.GetData(), FaceSize, FaceIndex, SkyDistance, bBuildMask);
}
