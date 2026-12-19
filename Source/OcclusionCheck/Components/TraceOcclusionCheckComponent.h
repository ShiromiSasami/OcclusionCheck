// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#pragma once

#include "CoreMinimal.h"
#include "Components/OcclusionCheckComponentBase.h"
#include "Engine/EngineTypes.h"
#include "Trace/TraceOcclusionSampler.h"
#include "TraceOcclusionCheckComponent.generated.h"

/** 球状に発射した物理ライントレースの遮蔽割合から屋内外を判定するコンポーネント。 */
UCLASS(ClassGroup=(Occlusion), meta=(BlueprintSpawnableComponent))
class OCCLUSIONCHECK_API UTraceOcclusionCheckComponent : public UOcclusionCheckComponentBase
{
	GENERATED_BODY()

public:
	UTraceOcclusionCheckComponent();

	/** 各トレースの長さ(uu)。キャプチャ経路のSkyDistanceに相当。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion", meta=(ClampMin="1.0"))
	float TraceDistance = 20000.0f;

	/** 各トレースに使うコリジョンチャンネル。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion")
	TEnumAsByte<ECollisionChannel> TraceChannel = ECC_Visibility;

	/** 単純コリジョンではなく詳細(per-poly)コリジョンでトレースする。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion")
	bool bTraceComplex = false;

	/** 全トレースからオーナー自身を除外する。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion|Blacklist")
	bool bIgnoreOwner = true;

	/** 全トレースから除外する追加のアクター。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion|Blacklist")
	TArray<TObjectPtr<AActor>> IgnoredActors;

	/** true:非同期のトレースバッチ。false:サンプルごとに同期トレース。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion|Performance")
	bool bUseAsyncTrace = true;

protected:
	virtual void OnRegister() override;
#if WITH_EDITOR
	virtual void PostLoad() override;
	virtual void PreSave(FObjectPreSaveContext SaveContext) override;
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	virtual bool CanEditChange(const FProperty* InProperty) const override;
#endif
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual float SampleRawOcclusion() override;
	virtual FString GetDebugDetail() const override;
	virtual void DrawMethodDebug() const override;

private:

	/** 1サンプルあたり球状に飛ばすトレース方向数。多いほど精度は上がるがコストも増える。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Occlusion", meta=(AllowPrivateAccess="true", ClampMin="4", UIMin="8", UIMax="256"))
	int32 NumTraceDirections = 64;

#if WITH_EDITOR
	/** エディタで方向を生成し、保存対象の配列を更新する。 */
	void RebuildDirections();
#endif

	/** 同期/非同期トレース共通のFCollisionQueryParamsを構築する。 */
	FCollisionQueryParams MakeQueryParams() const;

	FTraceOcclusionSampler TraceSampler;

	/** 実行前に生成・保存した方向。ランタイムでは読み取りのみ。 */
	UPROPERTY()
	TArray<FVector> CachedDirections;

	/** サンプラーが返した直近の生の遮蔽値。バッチ進行中のサンプルにも使う。 */
	float LastRawOcclusion = 0.0f;
};
