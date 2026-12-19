// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#pragma once

#include "CoreMinimal.h"
#include "OcclusionProbeSample.generated.h"

/** ベイク済みプローブ値の取得元コンテナ種別。 */
UENUM(BlueprintType)
enum class EOcclusionProbeSourceType : uint8
{
	/** 選択用のみ。データがあるVolumetricLightmapを優先し、なければVolumeLightingSamplesを使う。 */
	Auto,

	/** ボリュメトリックライトマップのブリックデータから読み取る。 */
	VolumetricLightmap,

	/** スパースボリュームライティングサンプルの八分木から読み取る。 */
	VolumeLightingSamples,

	/** 解決結果のみ。このワールドに読み取れるベイクデータが無い。 */
	None
};

/** ログやデバッグ表示用に、プローブ取得元を文字列化する。 */
inline const TCHAR* LexToString(EOcclusionProbeSourceType SourceType)
{
	switch (SourceType)
	{
	case EOcclusionProbeSourceType::Auto:
		return TEXT("Auto");
	case EOcclusionProbeSourceType::VolumetricLightmap:
		return TEXT("VolumetricLightmap");
	case EOcclusionProbeSourceType::VolumeLightingSamples:
		return TEXT("VolumeLightingSamples");
	case EOcclusionProbeSourceType::None:
		return TEXT("None");
	default:
		return TEXT("Unknown");
	}
}

/** 世界座標で補間した、Lightmassベイク済みプローブの1サンプル値。 */
struct OCCLUSIONCHECK_API FOcclusionProbeSample
{
	/** 空ベントノーマル長 [0,1]。1で全天可視、0で完全に閉塞。bSkyVisibilityAvailableが真のときのみ有効。 */
	float SkyVisibility = 1.0f;

	/** ベイク済みディレクショナルライトの遮蔽度 [0,1]。1で光が届く、0で完全に遮蔽。 */
	float DirectionalLightShadowing = 1.0f;

	/** SkyVisibilityを取得できたか。偽なら数値を判定に使わない。 */
	bool bSkyVisibilityAvailable = false;

	/** DirectionalLightShadowingを取得できたか。偽なら数値を判定に使わない。 */
	bool bDirectionalShadowingAvailable = false;
};
