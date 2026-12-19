// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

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
	RTResource->ReadLinearColorPixels(FaceDepth, FReadSurfaceDataFlags(RCM_MinMax));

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

void FCubeDepthSyncReadback::RequestFace(int32 FaceIndex, UTextureRenderTarget2D* FaceTarget, float SkyDistance, bool bBuildMask, FCubeFaceAggregator& Aggregator)
{
	SampleFace(FaceTarget, FaceIndex, SkyDistance, bBuildMask, Aggregator);

	PendingResult = Aggregator.GetSample();
	bHasResult = true;
}

FCubeOcclusionSample FCubeDepthSyncReadback::TakeResult()
{
	bHasResult = false;
	return MoveTemp(PendingResult);
}
