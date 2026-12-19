// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#pragma once

#include "CoreMinimal.h"

/** 全遮蔽コンポーネント共通の遮蔽率スムージング・ヒステリシス処理。 */
struct OCCLUSIONCHECK_API FOcclusionSmoothing
{
	/** 遮蔽率をRawOcclusionへ補間し、囲まれ/開放のヒステリシスを判定する。状態が変わればtrueを返す。 */
	static bool UpdateRatioAndEnclosure(float RawOcclusion, float SampleInterval, float SmoothingSpeed,
		float EnclosedThreshold, float OpenThreshold, float& InOutOcclusionRatio, bool& InOutIsEnclosed);
};
