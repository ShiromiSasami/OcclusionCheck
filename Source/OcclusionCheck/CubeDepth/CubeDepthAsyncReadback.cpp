// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#include "CubeDepth/CubeDepthAsyncReadback.h"
#include "CubeDepth/CubeFaceAggregator.h"
#include "Engine/TextureRenderTarget2D.h"
#include "TextureResource.h"
#include "RHIGPUReadback.h"
#include "RenderingThread.h"

FCubeDepthAsyncReadback::FCubeDepthAsyncReadback() = default;
FCubeDepthAsyncReadback::~FCubeDepthAsyncReadback() = default;

void FCubeDepthAsyncReadback::RequestFace(int32 FaceIndex, UTextureRenderTarget2D* FaceTarget, float SkyDistance, bool bBuildMask, FCubeFaceAggregator& Aggregator)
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

	if (!ensureMsgf(FaceTarget->SizeX > 0 && FaceTarget->SizeX == FaceTarget->SizeY,
		TEXT("CubeDepthAsyncReadback: expected a square face target, got %dx%d; skipping face %d."), FaceTarget->SizeX, FaceTarget->SizeY, FaceIndex))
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
	{
		FScopeLock Lock(&ResultCriticalSection);
		bCopyEnqueueFailed = false;
		bCopyEnqueued = false;
	}

	FCubeDepthAsyncReadback* Self = this;
	ENQUEUE_RENDER_COMMAND(CubeDepthAsyncReadback_RequestCopy)(
		[Self, RTResource](FRHICommandListImmediate& RHICmdList)
		{
			FRHITexture* SourceTexture = RTResource->GetTextureRHI();
			if (SourceTexture == nullptr)
			{
				FScopeLock Lock(&Self->ResultCriticalSection);
				Self->bCopyEnqueueFailed = true;
				return;
			}

			Self->Readback->EnqueueCopy(RHICmdList, SourceTexture, FIntVector::ZeroValue, /*SourceSlice=*/0, FIntVector::ZeroValue);

			FScopeLock Lock(&Self->ResultCriticalSection);
			Self->bCopyEnqueued = true;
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

	{
		FScopeLock Lock(&ResultCriticalSection);
		if (bCopyEnqueueFailed)
		{
			bCopyEnqueueFailed = false;
			bRequestInFlight = false;
			return;
		}

		if (!bCopyEnqueued)
		{
			return;
		}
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

				if (DepthTexels != nullptr && ensureMsgf(RowPitchInPixels >= FaceSize,
					TEXT("CubeDepthAsyncReadback: row pitch %d is narrower than face size %d; skipping face %d."), RowPitchInPixels, FaceSize, FaceIndex))
				{
					const float* ReduceSource = DepthTexels;
					TArray<float> TightRow;
					if (RowPitchInPixels > FaceSize)
					{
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
