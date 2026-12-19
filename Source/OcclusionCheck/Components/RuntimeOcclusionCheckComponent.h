// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#pragma once

#include "CoreMinimal.h"
#include "Components/OcclusionCheckComponentBase.h"
#include "Engine/EngineTypes.h"
#include "CubeDepth/CubeDepthAsyncReadback.h"
#include "CubeDepth/CubeDepthSyncReadback.h"
#include "CubeDepth/CubeFaceAggregator.h"
#include "RuntimeOcclusionCheckComponent.generated.h"

class USceneCaptureComponent2D;
class UTextureRenderTarget2D;
class UTexture2D;
class UCanvas;
class APlayerController;

/** 周囲のシーン深度キューブマップから遮蔽率を求め、屋内外を判定するコンポーネント。 */
UCLASS(ClassGroup=(Occlusion), meta=(BlueprintSpawnableComponent))
class OCCLUSIONCHECK_API URuntimeOcclusionCheckComponent : public UOcclusionCheckComponentBase
{
	GENERATED_BODY()

public:
	URuntimeOcclusionCheckComponent();

	/** 1面あたりの深度キャプチャ解像度。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion", meta=(ClampMin="1", UIMin="4", UIMax="128"))
	int32 CubemapResolution = 16;

	/** 空と判定する深度距離(uu)。キャプチャのカリング距離も兼ねる。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion", meta=(ClampMin="1.0"))
	float SkyDistance = 20000.0f;

	/** 前回キャプチャからこの距離以上動くまで再キャプチャしない。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion", meta=(ClampMin="1.0", UIMin="1.0", UIMax="100.0"))
	float MinCaptureMoveDistance = 10.0f;

	/** true:非同期GPU読み戻し。false:同期読み戻しでゲームスレッドを止める。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion|Performance")
	bool bUseAsyncReadback = true;

	/** 全面の深度キャプチャから除外するアクター。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion|Blacklist")
	TArray<TObjectPtr<AActor>> BlacklistActors;

	/** 深度キャプチャからパーティクルを除外する。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion|Blacklist")
	bool bHideParticles = false;

	/** 深度キャプチャからインスタンスフォリッジを除外する。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion|Blacklist")
	bool bHideFoliage = false;

	/** 深度キャプチャからスケルタルメッシュを除外する。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion|Blacklist")
	bool bHideSkeletalMeshes = false;

	/** 深度キャプチャから半透明ジオメトリを除外する。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion|Blacklist")
	bool bHideTranslucency = false;

	/** 深度キャプチャからデカールを除外する。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion|Blacklist")
	bool bHideDecals = false;

	/** bShowDebug時に表示する4x3クロス配置キューブ面マスクの画面サイズ(px)。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion|Debug")
	FVector2D DebugMaskDisplaySize = FVector2D(576.0f, 432.0f);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual float SampleRawOcclusion() override;

#if WITH_EDITOR
	/** エディタでのプロパティ変更を即座にフェイスキャプチャへ反映する。 */
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

private:
	/** オーナーが移動した際に呼ばれるトランスフォーム更新イベント。 */
	void OnCaptureTransformUpdated(USceneComponent* UpdatedComponent, EUpdateTransformFlags UpdateTransformFlags, ETeleportType Teleport);

	/** EnqueueCaptureで1面を積み、すぐに読み戻しを進める。 */
	void TriggerCapture(const FVector& CurrentLocation);

	/** 現在位置で次の1面をキャプチャし、読み戻し待ちキューへ積む。 */
	void EnqueueCapture(const FVector& CurrentLocation);

	/** 設定と実行中の要求から、いま使う読み戻し経路を返す。 */
	ICubeDepthReadback& GetActiveReadback();

	/** 完了した結果があれば1件だけ消費する。 */
	void ConsumeReadyResult();

	/** 1フレーム分だけ進める。完了を1件消費し、空いていれば次の面を1件要求する。 */
	void PumpReadback();

	/** 読み戻し完了サンプルをRawOcclusion/デバッグ表示へ反映する。 */
	void ApplySample(const FCubeOcclusionSample& Sample);

	/** 画面左上にbShowDebugのキューブマスクパネルを描画する。 */
	void OnDebugDraw(UCanvas* Canvas, APlayerController* PC);

	/** 読み戻したマスク画素をDebugMaskTextureへ書き込む。 */
	void UpdateDebugMaskTexture(const FCubeOcclusionSample& Sample);

	/** 現在位置にデバッグ球と各面方向の座標軸を描画する。 */
	void DrawDebugCapturePoint();

	/** BlacklistActorsと非表示フラグを全6面のキャプチャへ適用する。 */
	void ApplyCaptureBlacklist();

	/** SkyDistance/CubemapResolutionの変更をキャプチャリグへ反映する。 */
	void EnsureCaptureRig();

	/** SkyDistanceを1.0以上にクランプした実効値。 */
	float GetEffectiveSkyDistance() const;

	/** 6方向固定のシーンキャプチャコンポーネント。 */
	UPROPERTY()
	TObjectPtr<USceneCaptureComponent2D> FaceCaptures[NumCubeFaces];

	/** 6面分の深度レンダーターゲット。CubemapResolution変更時に再生成。 */
	UPROPERTY()
	TObjectPtr<UTextureRenderTarget2D> FaceRenderTargets[NumCubeFaces];

	/** デバッグクロス画像のアップロード先テクスチャ。bShowDebug時のみ更新。 */
	UPROPERTY()
	TObjectPtr<UTexture2D> DebugMaskTexture;

	FDelegateHandle DebugDrawHandle;

	FVector LastCaptureLocation = FVector::ZeroVector;

	/** 直近の読み戻しから得た生の遮蔽値(1-開放率)。 */
	float RawOcclusion = 0.0f;

	/** 非同期GPU読み戻しの状態マシン。bUseAsyncReadback時のみ駆動。 */
	FCubeDepthAsyncReadback AsyncReadback;

	/** ゲームスレッドを止める同期GPU読み戻し。bUseAsyncReadbackがfalseの間の経路。 */
	FCubeDepthSyncReadback SyncReadback;

	/** 同期/非同期読み戻し共通の6面集約状態。 */
	FCubeFaceAggregator Aggregator;

	/** キャプチャ済みで未読み戻しのface番号キュー。 */
	TArray<int32> PendingFaceQueue;

	/** ラウンドロビンで次にキャプチャするface番号(0-5)。 */
	int32 NextFaceToCapture = 0;

	/** BeginPlayのプライミングで完了したface数。 */
	int32 PrimeFacesCompleted = 0;

	/** 6面すべてを1回キャプチャ済み(プライミング完了)。 */
	bool bInitialPrimeComplete = false;

	/** リグへ最後に適用した解像度と空距離(差分検出用)。 */
	int32 CachedRigResolution = 0;
	float CachedRigSkyDistance = 0.0f;
};
