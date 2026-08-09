// Copyright Epic Games, Inc. All Rights Reserved.

#include "CubeDepthAsyncReadback.h"
#include "CubeFaceAggregator.h"
#include "Engine/TextureRenderTarget2D.h"
#include "TextureResource.h"
#include "RHIGPUReadback.h"
#include "RenderingThread.h"

FCubeDepthAsyncReadback::FCubeDepthAsyncReadback() = default;
FCubeDepthAsyncReadback::~FCubeDepthAsyncReadback() = default;

void FCubeDepthAsyncReadback::RequestFaceReadback(int32 FaceIndex, UTextureRenderTarget2D* FaceTarget, float SkyDistance, bool bBuildMask, FCubeFaceAggregator& Aggregator)
{
	if (FaceTarget == nullptr || bRequestInFlight)
	{
		return;
	}

	FTextureRenderTargetResource* RTResource = FaceTarget->GameThread_GetRenderTargetResource();
	if (RTResource == nullptr)
	{
		return;
	}

	if (!Readback.IsValid())
	{
		Readback = MakeUnique<FRHIGPUTextureReadback>(TEXT("CubeDepthAsyncReadback_Face"));
	}

	InFlightFaceIndex = FaceIndex;
	PendingSkyDistance = SkyDistance;
	bPendingBuildMask = bBuildMask;
	PendingFaceSize = FaceTarget->SizeX;
	PendingAggregator = &Aggregator;
	bRequestInFlight = true;
	bReduceDispatched = false;

	FCubeDepthAsyncReadback* Self = this;
	ENQUEUE_RENDER_COMMAND(CubeDepthAsyncReadback_RequestCopy)(
		[Self, RTResource](FRHICommandListImmediate& RHICmdList)
		{
			FRHITexture* SourceTexture = RTResource->GetTextureRHI();
			if (SourceTexture == nullptr)
			{
				return;
			}

			Self->Readback->EnqueueCopy(RHICmdList, SourceTexture, FIntVector::ZeroValue, /*SourceSlice=*/0, FIntVector::ZeroValue);
		});
}

bool FCubeDepthAsyncReadback::HasResult() const
{
	FScopeLock Lock(&ResultCriticalSection);
	return bHasResult;
}

void FCubeDepthAsyncReadback::Poll()
{
	if (!bRequestInFlight || bReduceDispatched)
	{
		return;
	}

	if (!Readback.IsValid() || !Readback->IsReady())
	{
		return;
	}

	bReduceDispatched = true;

	FCubeDepthAsyncReadback* Self = this;
	const int32 FaceIndex = InFlightFaceIndex;
	const float SkyDistance = PendingSkyDistance;
	const bool bBuildMask = bPendingBuildMask;
	const int32 FaceSize = PendingFaceSize;
	FCubeFaceAggregator* Aggregator = PendingAggregator;

	ENQUEUE_RENDER_COMMAND(CubeDepthAsyncReadback_Reduce)(
		[Self, FaceIndex, SkyDistance, bBuildMask, FaceSize, Aggregator](FRHICommandListImmediate& RHICmdList)
		{
			if (FaceSize > 0)
			{
				int32 RowPitchInPixels = 0;
				const float* DepthTexels = static_cast<const float*>(Self->Readback->Lock(RowPitchInPixels));

				if (DepthTexels != nullptr)
				{
					const float* ReduceSource = DepthTexels;
					TArray<float> TightRow;
					if (RowPitchInPixels != FaceSize)
					{
						// Staging row pitch may be padded for GPU alignment; copy into a tightly-packed buffer first.
						TightRow.SetNumUninitialized(FaceSize * FaceSize);
						for (int32 Row = 0; Row < FaceSize; ++Row)
						{
							FMemory::Memcpy(TightRow.GetData() + Row * FaceSize, DepthTexels + Row * RowPitchInPixels, FaceSize * sizeof(float));
						}
						ReduceSource = TightRow.GetData();
					}

					Aggregator->SubmitFace(ReduceSource, FaceSize, FaceIndex, SkyDistance, bBuildMask);
				}

				Self->Readback->Unlock();
			}

			FScopeLock Lock(&Self->ResultCriticalSection);
			Self->PendingResult = Aggregator->GetSample();
			Self->bHasResult = true;
		});
}

FCubeOcclusionSample FCubeDepthAsyncReadback::TakeResult()
{
	FCubeOcclusionSample Result;
	{
		FScopeLock Lock(&ResultCriticalSection);
		Result = MoveTemp(PendingResult);
		bHasResult = false;
	}

	bRequestInFlight = false;
	bReduceDispatched = false;
	return Result;
}
