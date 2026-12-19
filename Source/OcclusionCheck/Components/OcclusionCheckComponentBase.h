// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "Shared/EnclosureStateChanged.h"
#include "OcclusionCheckComponentBase.generated.h"

/** 4方式の遮蔽判定コンポーネントが共有する、平滑化・状態通知・デバッグ表示の土台。 */
UCLASS(Abstract)
class OCCLUSIONCHECK_API UOcclusionCheckComponentBase : public USceneComponent
{
	GENERATED_BODY()

public:
	UOcclusionCheckComponentBase();

	/** サンプリングと平滑化を行う周期(秒)。0以下にはできない。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion", meta=(ClampMin="0.01"))
	float SampleInterval = 0.2f;

	/** 遮蔽値への補間速度(FInterpTo)。0で即時反映。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion", meta=(ClampMin="0.0"))
	float SmoothingSpeed = 3.0f;

	/** OcclusionRatioがこの値以上で「閉」と判定する(ヒステリシス上限)。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion", meta=(ClampMin="0.0", ClampMax="1.0"))
	float EnclosedThreshold = 0.7f;

	/** OcclusionRatioがこの値以下で「開」に戻す(ヒステリシス下限)。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion", meta=(ClampMin="0.0", ClampMax="1.0"))
	float OpenThreshold = 0.3f;

	/** サンプルごとに遮蔽率と状態を画面表示する。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion|Debug")
	bool bShowDebug = false;

	/** 平滑化済み遮蔽率(0=完全開放, 1=完全遮蔽)。SampleInterval毎に更新。 */
	UPROPERTY(BlueprintReadOnly, Category="Occlusion")
	float OcclusionRatio = 0.0f;

	/** OcclusionRatioをヒステリシス判定した結果の閉鎖状態。 */
	UPROPERTY(BlueprintReadOnly, Category="Occlusion")
	bool bIsEnclosed = false;

	/** bIsEnclosedが反転した時だけ発火するデリゲート。 */
	UPROPERTY(BlueprintAssignable, Category="Occlusion")
	FOnEnclosureStateChanged OnEnclosureStateChanged;

protected:
	/** 方式ごとの生の遮蔽値(0=開放, 1=遮蔽)を返す。 */
	virtual float SampleRawOcclusion() PURE_VIRTUAL(UOcclusionCheckComponentBase::SampleRawOcclusion, return 0.0f;);

	/** 画面デバッグ表示の末尾に足す方式固有の文字列。 */
	virtual FString GetDebugDetail() const { return FString(); }

	/** bShowDebug時の方式固有のデバッグ描画。 */
	virtual void DrawMethodDebug() const {}

	/** 初回サンプルを取り、以降SampleInterval毎のタイマーを開始する。派生が準備完了後に呼ぶ。 */
	void StartSampling();

	/** サンプリングタイマーを止める。派生のEndPlayが呼ぶ。 */
	void StopSampling();

	/** 生の値を取り直して平滑化し、状態更新とデバッグ描画を行う。 */
	void UpdateSmoothing();

private:
	FTimerHandle SampleTimerHandle;
};
