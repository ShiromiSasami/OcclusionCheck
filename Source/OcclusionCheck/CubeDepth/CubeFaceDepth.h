// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#pragma once

#include "CoreMinimal.h"
#include "CubeDepth/CubeOcclusionSample.h"

/** 1面分の深度テクセルから開放判定を行う。 */
class OCCLUSIONCHECK_API FCubeFaceDepth
{
public:
	/** 開放/総テクセル数を加算する。面の向きには依存しない。 */
	static void CountOpen(
		const float* DepthTexels, int32 FaceSize, float SkyDistance,
		int64& InOutOpenCount, int64& InOutTotalCount);

	/** 4x3クロス展開図の該当セルへ開放/遮蔽の色を書き込む。 */
	static void UpdateDebugMaskFace(
		const float* DepthTexels, int32 FaceSize, int32 FaceIndex,
		float SkyDistance, FCubeOcclusionSample& InOutSample);
};
