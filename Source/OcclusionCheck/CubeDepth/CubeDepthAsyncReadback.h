// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "HAL/CriticalSection.h"
#include "CubeDepth/CubeOcclusionSample.h"

class UTextureRenderTarget2D;
class FRHIGPUTextureReadback;
class FCubeFaceAggregator;

/**
 * Non-blocking single-face readback, used when URuntimeOcclusionCheckComponent::bUseAsyncReadback is true.
 * The caller captures and requests a readback for a single cube face per call (round-robin or burst,
 * decided by the caller), instead of all 6 faces in one burst. Since only one face is ever in flight
 * at a time, a single persistent FRHIGPUTextureReadback is enough.
 *
 * Aggregation across faces is delegated to a caller-owned FCubeFaceAggregator (shared with
 * FCubeDepthSyncReadback so both readback paths agree on the result shape) rather than being owned
 * here, so this class only handles the RHI timing state machine.
 *
 * Usage: call RequestFaceReadback() for one face (only when !IsRequestInFlight()), then call Poll()
 * every game thread tick until HasResult() is true, then TakeResult() to retrieve the latest full
 * aggregate sample.
 *
 * Thread-safety: FRHIGPUTextureReadback::Lock()/Unlock() are only safe to call on the render thread
 * (see FCubeDepthAsyncReadback's original doc reference: LandscapeAsyncTextureReadback.h's
 * IsReady()-poll / render-thread-Lock pattern). Only IsReady() is a plain fence check safe to poll
 * from the game thread. Poll() therefore does the actual Lock/Reduce/Unlock work inside a single
 * ENQUEUE_RENDER_COMMAND once the in-flight face reports ready (including the Aggregator.SubmitFace()
 * call, which is safe here because the caller never has a sync readback into the same Aggregator in
 * flight concurrently), and hands the updated aggregate back to the game thread through a
 * critical-section-guarded member.
 */
class OCCLUSIONCHECK_API FCubeDepthAsyncReadback
{
public:
	FCubeDepthAsyncReadback();
	~FCubeDepthAsyncReadback();

	/**
	 * Enqueues the copy-to-staging for a single face. Non-blocking. Must not be called while
	 * IsRequestInFlight().
	 * @param FaceIndex   ECubeFace index (0=+X, 1=-X, 2=+Y, 3=-Y, 4=+Z, 5=-Z) that FaceTarget was
	 *                    just captured for.
	 * @param Aggregator  Must outlive this readback's in-flight request (caller owns it alongside this object).
	 */
	void RequestFaceReadback(int32 FaceIndex, UTextureRenderTarget2D* FaceTarget, float SkyDistance, bool bBuildMask, FCubeFaceAggregator& Aggregator);

	/** True from RequestFaceReadback() until TakeResult() retrieves the completed sample. */
	bool IsRequestInFlight() const { return bRequestInFlight; }

	/** Call every game thread tick while IsRequestInFlight() to advance the readback state machine. */
	void Poll();

	/** True once Poll() has finished reducing the in-flight face and an updated aggregate is waiting to be taken. */
	bool HasResult() const;

	/** Retrieves and clears the completed result (the full 6-face aggregate, current as of the latest face). Only valid to call when HasResult() is true. */
	FCubeOcclusionSample TakeResult();

private:
	TUniquePtr<FRHIGPUTextureReadback> Readback;

	int32 InFlightFaceIndex = -1;
	bool bRequestInFlight = false;
	bool bReduceDispatched = false;
	float PendingSkyDistance = 0.0f;
	bool bPendingBuildMask = false;
	int32 PendingFaceSize = 0;
	FCubeFaceAggregator* PendingAggregator = nullptr;

	mutable FCriticalSection ResultCriticalSection;
	FCubeOcclusionSample PendingResult;
	bool bHasResult = false;

	// Set by the copy render command when it could not enqueue (the render target had no RHI texture
	// yet, which BeginPlay's first capture can hit). Without it the fence is never signalled, IsReady()
	// stays false forever, and the request would sit in flight permanently -- blocking every later face.
	bool bCopyEnqueueFailed = false;

	// Set by the copy render command once EnqueueCopy has actually run. Poll() waits for it before
	// consulting IsReady(), because the readback fence is only cleared inside EnqueueCopy: polling
	// earlier would read the *previous* copy's still-signalled fence and reduce a face whose GPU copy
	// has not happened yet.
	bool bCopyEnqueued = false;
};
