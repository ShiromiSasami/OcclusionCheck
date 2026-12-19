// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#pragma once

#include "CoreMinimal.h"
#include "Shared/EnclosureStateChanged.h"

class USceneComponent;

DECLARE_LOG_CATEGORY_EXTERN(LogOcclusionCheck, Log, All);

/** 平滑化とヒステリシス判定のチューニング値。 */
struct FOcclusionStateSettings
{
	float SampleInterval = 0.2f;
	float SmoothingSpeed = 3.0f;
	float EnclosedThreshold = 0.7f;
	float OpenThreshold = 0.3f;
	bool bShowDebug = false;
};

/** 平滑化後の状態更新・ログ・デリゲート発火・画面表示をまとめる。 */
struct OCCLUSIONCHECK_API FOcclusionStateUpdate
{
	/** 生の遮蔽値を平滑化し、状態変化のログとデリゲート発火、画面デバッグ表示を行う。 */
	static void Apply(const USceneComponent& Owner, float RawOcclusion,
		const FOcclusionStateSettings& Settings, const FString& DebugDetail,
		FOnEnclosureStateChanged& OnEnclosureStateChanged,
		float& InOutOcclusionRatio, bool& InOutIsEnclosed);
};
