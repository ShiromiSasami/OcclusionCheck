// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#pragma once

#include "CoreMinimal.h"
#include "HAL/CriticalSection.h"
#include "CubeDepth/CubeDepthReadback.h"

class UTextureRenderTarget2D;
class FRHIGPUTextureReadback;
class FCubeFaceAggregator;

/** 1面ずつの非同期GPUデプスリードバックを管理し、結果をAggregatorへ渡す。 */
class OCCLUSIONCHECK_API FCubeDepthAsyncReadback : public ICubeDepthReadback
{
public:
	FCubeDepthAsyncReadback();
	virtual ~FCubeDepthAsyncReadback() override;

	/** 指定FaceIndex面のステージングコピーを非同期に要求する(実行中は呼び出し不可)。 */
	virtual void RequestFace(int32 FaceIndex, UTextureRenderTarget2D* FaceTarget, float SkyDistance, bool bBuildMask, FCubeFaceAggregator& Aggregator) override;

	/** RequestFace呼び出しからTakeResultで取得するまでtrueを返す。 */
	virtual bool IsRequestInFlight() const override { return bRequestInFlight; }

	/** リクエスト中は毎ティック呼び出し、リードバックの状態機械を進める。 */
	virtual void Poll() override;

	/** Poll完了後、取得可能な集計済みサンプルがある間trueを返す。 */
	virtual bool HasResult() const override;

	/** 完了した6面集計済みサンプルを取り出し、内部状態をクリアする。 */
	virtual FCubeOcclusionSample TakeResult() override;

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

	/** コピーコマンドがEnqueueCopyに失敗した。フェンスが永久に未通知になるのを防ぐ。 */
	bool bCopyEnqueueFailed = false;

	/** EnqueueCopyが実行済み。Poll()はこれを待ってからIsReady()を見る。 */
	bool bCopyEnqueued = false;
};
