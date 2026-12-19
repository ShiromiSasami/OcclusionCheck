// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#pragma once

#include "CoreMinimal.h"
#include "CubeDepth/CubeOcclusionSample.h"

/** 6面分の開放/総テクセル数とデバッグマスクを1面ずつ集計する。 */
class OCCLUSIONCHECK_API FCubeFaceAggregator
{
public:
	/** 1面分の深度データを集計に反映し、OpenFractionを再計算する。 */
	void SubmitFace(const float* DepthTexels, int32 FaceSize, int32 FaceIndex, float SkyDistance, bool bBuildMask);

	const FCubeOcclusionSample& GetSample() const { return Sample; }

private:
	/** FaceSize変更時にカウントとマスクを再初期化する。 */
	void EnsureInitialized(int32 FaceSize, bool bBuildMask);

	FCubeOcclusionSample Sample;
	int64 OpenCountPerFace[NumCubeFaces] = {};
	int64 TotalCountPerFace[NumCubeFaces] = {};
	bool bCountsInitialized = false;

	/** 現在のカウントとマスクを構築したFaceSize。異なる値が来たら両方を作り直す。 */
	int32 CachedFaceSize = 0;
};
