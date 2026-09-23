// Copyright Epic Games, Inc. All Rights Reserved.

#include "CubeDepth/CubeDepthAsyncReadback.h"
#include "CubeDepth/CubeFaceAggregator.h"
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

	// The reduce in Poll() reads FaceSize * FaceSize floats out of the staging buffer using SizeX alone,
	// so a non-square target would run past its end -- on the render thread, where an over-read is far
	// harder to trace back than the game-thread one FCubeDepthSyncReadback::SampleFace() already guards
	// against. Refusing the request leaves the aggregator's previous ("unsampled = open") value for this
	// face and lets the caller move on to the next one, matching the synchronous path's degradation.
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
				// Report the miss instead of returning quietly: nothing would signal the readback fence,
				// so IsReady() would never become true and Poll() would leave this request in flight for
				// the rest of the component's life.
				FScopeLock Lock(&Self->ResultCriticalSection);
				Self->bCopyEnqueueFailed = true;
				return;
			}

			Self->Readback->EnqueueCopy(RHICmdList, SourceTexture, FIntVector::ZeroValue, /*SourceSlice=*/0, FIntVector::ZeroValue);

			// EnqueueCopy is what clears the readback fence, so only now is IsReady() a statement about
			// *this* request rather than the previous one.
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
			// Abandon the request so the caller can queue the next face. No sample is produced, which
			// leaves the aggregator's previous (or "unsampled = open") value for this face in place --
			// the same safe degradation the synchronous path takes when it skips a face.
			bCopyEnqueueFailed = false;
			bCopyEnqueued = false;
			bRequestInFlight = false;
			bReduceDispatched = false;
			return;
		}

		if (!bCopyEnqueued)
		{
			// The copy command hasn't run on the render thread yet. IsReady() would still be reporting on
			// the previously completed copy, whose fence stays signalled until EnqueueCopy clears it.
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

				// A pitch narrower than the face means the staged texture is not the FaceSize * FaceSize
				// square this request was set up for, so every row below would read past the end of its
				// row. Skipping the face (rather than reducing a short buffer) leaves the aggregator's
				// previous value in place, the same safe default the synchronous path takes.
				if (DepthTexels != nullptr && ensureMsgf(RowPitchInPixels >= FaceSize,
					TEXT("CubeDepthAsyncReadback: row pitch %d is narrower than face size %d; skipping face %d."), RowPitchInPixels, FaceSize, FaceIndex))
				{
					const float* ReduceSource = DepthTexels;
					TArray<float> TightRow;
					if (RowPitchInPixels > FaceSize)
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
