// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#pragma once

#include "CoreMinimal.h"
#include "CubeDepth/CubeDepthReadback.h"

class UTextureRenderTarget2D;
class FCubeFaceAggregator;

/** 同期方式で1面ずつデプスをリードバックし、共有Aggregatorへ集計する(ゲームスレッド専用)。 */
class OCCLUSIONCHECK_API FCubeDepthSyncReadback : public ICubeDepthReadback
{
public:
	/** 指定FaceIndex面のデプスターゲットを読み取り、Aggregatorへ集計する。 */
	static void SampleFace(UTextureRenderTarget2D* FaceTarget, int32 FaceIndex, float SkyDistance, bool bBuildMask, FCubeFaceAggregator& Aggregator);

	virtual void RequestFace(int32 FaceIndex, UTextureRenderTarget2D* FaceTarget, float SkyDistance, bool bBuildMask, FCubeFaceAggregator& Aggregator) override;
	virtual bool IsRequestInFlight() const override { return false; }
	virtual void Poll() override {}
	virtual bool HasResult() const override { return bHasResult; }
	virtual FCubeOcclusionSample TakeResult() override;

private:
	/** RequestFaceがその場で読み切った集計結果。TakeResultで取り出す。 */
	FCubeOcclusionSample PendingResult;

	bool bHasResult = false;
};
