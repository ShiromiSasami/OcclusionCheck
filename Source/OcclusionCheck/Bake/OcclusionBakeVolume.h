// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Volume.h"
#include "CubeDepth/CubeOcclusionSample.h"
#include "OcclusionBakeVolume.generated.h"

class USceneCaptureComponent2D;
class UTextureRenderTarget2D;
class UOcclusionBakeData;

DECLARE_LOG_CATEGORY_EXTERN(LogOcclusionBake, Log, All);

/** 配置したブラシ範囲内を6方向深度キャプチャで走査し、開放率グリッドをベイクするボリューム。 */
UCLASS(hidecategories=(Collision, Brush, Attachment, Physics, Volume))
class OCCLUSIONCHECK_API AOcclusionBakeVolume : public AVolume
{
	GENERATED_BODY()

public:
	AOcclusionBakeVolume();

	/** サンプル点の目標間隔(uu)。実際のセルサイズはこれから算出される。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion|Bake|Grid", meta=(ClampMin="10.0"))
	float TargetGridSpacing = 200.0f;

	/** 各グリッド点で6面キャプチャする深度キューブマップの1面あたりの解像度。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion|Bake", meta=(ClampMin="1"))
	int32 CubemapResolution = 16;

	/** この距離(uu)以上の深度を開放空とみなす閾値。キャプチャのカリング距離にも使う。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion|Bake", meta=(ClampMin="1.0"))
	float SkyDistance = 20000.0f;

	/** 全面キャプチャから除外し、遮蔽物として数えないアクター。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion|Blacklist")
	TArray<TObjectPtr<AActor>> BlacklistActors;

	/** パーティクルをベイクキャプチャから除外する。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion|Blacklist")
	bool bHideParticles = false;

	/** インスタンスフォリッジをベイクキャプチャから除外する。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion|Blacklist")
	bool bHideFoliage = false;

	/** スケルタルメッシュをベイクキャプチャから除外する。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion|Blacklist")
	bool bHideSkeletalMeshes = false;

	/** 半透明ジオメトリをベイクキャプチャから除外する。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion|Blacklist")
	bool bHideTranslucency = false;

	/** デカールをベイクキャプチャから除外する。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion|Blacklist")
	bool bHideDecals = false;

	/** ベイク結果のグリッドを書き込むデータアセット。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion|Bake")
	TObjectPtr<UOcclusionBakeData> BakeDataAsset;

	/** ボリューム範囲とサンプル点をエディタビューポートに表示する。 */
	UPROPERTY(EditAnywhere, Category="Occlusion|Debug")
	bool bShowDebugGrid = false;

	/** 現在のブラシ範囲でグリッドをベイクし、BakeDataAssetへ書き込む。 */
	UFUNCTION(CallInEditor, Category="Occlusion|Bake")
	void BakeOcclusion();

	/** 現在のブラシ範囲とTargetGridSpacingから、総サンプル点数を返す。 */
	UFUNCTION(CallInEditor, Category="Occlusion|Bake")
	int32 EstimateSampleCount() const;

protected:
	virtual void Tick(float DeltaTime) override;
	virtual bool ShouldTickIfViewportsOnly() const override;

private:
	/** ベイクを開始できるかを検証し、できない理由をログに出してfalseを返す。 */
	bool CheckBakePreconditions() const;

	/** SkyDistanceを1.0以上にクランプした値を返す。 */
	float GetEffectiveSkyDistance() const;

	/** 6方向分のキャプチャコンポーネントとレンダーターゲットを構築・更新する。 */
	void EnsureCaptureRig();

	/** ベイク中に各グリッド点へ移動するキャプチャ用の子コンポーネント。 */
	UPROPERTY()
	TObjectPtr<USceneComponent> CaptureAnchor;

	/** 6方向分の深度シーンキャプチャコンポーネント。 */
	UPROPERTY()
	TObjectPtr<USceneCaptureComponent2D> FaceCaptures[NumCubeFaces];

	/** 6方向分の深度レンダーターゲット。CubemapResolution変更時に再生成される。 */
	UPROPERTY(Transient)
	TObjectPtr<UTextureRenderTarget2D> FaceRenderTargets[NumCubeFaces];

	/** FaceCapturesを生成・登録済みか。 */
	bool bCaptureRigReady = false;

	/** 現在のリグを構築した際の解像度とSkyDistance。編集による差分検出に使う。 */
	int32 CachedRigResolution = 0;
	float CachedRigSkyDistance = 0.0f;

	/** デバッグ描画上限超過の警告を出した直前のサンプル数。重複ログ抑制用。 */
	int32 LastLoggedOverCapSampleCount = 0;
};
