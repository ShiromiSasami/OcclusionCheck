// Copyright Epic Games, Inc. All Rights Reserved.

#include "CubeDepthSyncReadback.h"
#include "CubeFaceAggregator.h"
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

	const int32 FaceSize = FMath::RoundToInt(FMath::Sqrt(static_cast<float>(FaceDepth.Num())));

	TArray<float> FaceDepthValues;
	FaceDepthValues.Reserve(FaceDepth.Num());
	for (const FLinearColor& Texel : FaceDepth)
	{
		FaceDepthValues.Add(Texel.R);
	}

	Aggregator.SubmitFace(FaceDepthValues.GetData(), FaceSize, FaceIndex, SkyDistance, bBuildMask);
}
