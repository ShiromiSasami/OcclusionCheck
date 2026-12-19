// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#pragma once

#include "CoreMinimal.h"
#include "CubeDepth/CubeOcclusionSample.h"

class UTextureRenderTarget2D;
class FCubeFaceAggregator;

/** 1面分の深度リードバックを要求し、完了したサンプルを受け取る共通プロトコル。 */
class OCCLUSIONCHECK_API ICubeDepthReadback
{
public:
	virtual ~ICubeDepthReadback() = default;

	/** 指定FaceIndex面のリードバックを要求する。実行中は呼び出し不可。 */
	virtual void RequestFace(int32 FaceIndex, UTextureRenderTarget2D* FaceTarget, float SkyDistance, bool bBuildMask, FCubeFaceAggregator& Aggregator) = 0;

	/** 要求が完了待ちの間trueを返す。その場で読み切る実装は常にfalse。 */
	virtual bool IsRequestInFlight() const = 0;

	/** 状態を1歩進める。その場で読み切る実装は何もしない。 */
	virtual void Poll() = 0;

	/** 取り出せる集計済みサンプルがあるか。 */
	virtual bool HasResult() const = 0;

	/** 完了したサンプルを取り出し、内部状態をクリアする。 */
	virtual FCubeOcclusionSample TakeResult() = 0;
};
