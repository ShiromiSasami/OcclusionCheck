// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#pragma once

#include "CoreMinimal.h"
#include "Probe/OcclusionProbeSample.h"

class UWorld;

/** FOcclusionProbeSamplerと全プローブソースで共有するログカテゴリ。 */
DECLARE_LOG_CATEGORY_EXTERN(LogOcclusionProbe, Log, All);

/** 世界座標でLightmassベイク済みプローブ値を読み取る手段の1つ。 */
class OCCLUSIONCHECK_API IOcclusionProbeSource
{
public:
	virtual ~IOcclusionProbeSource() = default;

	/** この実装が読み取るベイク済みコンテナ種別。AutoやNoneは返さない。 */
	virtual EOcclusionProbeSourceType GetSourceType() const = 0;

	/** WorldLocationのベイク済みプローブ値を補間してOutSampleへ格納する。 */
	virtual bool Sample(const UWorld& World, const FVector& WorldLocation, FOcclusionProbeSample& OutSample) const = 0;
};
