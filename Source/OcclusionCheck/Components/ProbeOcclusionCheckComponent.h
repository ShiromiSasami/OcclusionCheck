// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#pragma once

#include "CoreMinimal.h"
#include "Components/OcclusionCheckComponentBase.h"
#include "Probe/OcclusionProbeSample.h"
#include "Probe/OcclusionProbeSampler.h"
#include "ProbeOcclusionCheckComponent.generated.h"

DECLARE_LOG_CATEGORY_EXTERN(LogProbeOcclusion, Log, All);

/** Lightmass焼き込み値から遮蔽率を導出する際に使う指標。 */
UENUM(BlueprintType)
enum class EProbeOcclusionMetric : uint8
{
	/** 1-空可視性(スカイベントノーマル長)から算出。要:定常スカイライト。 */
	SkyVisibility,
	/** 1-ディレクショナルライトの遮蔽度から算出。スカイライト不要。 */
	DirectionalLightShadowing,
	/** どちらの情報も取得できていない。 */
	None
};

/** Lightmassが焼き込んだプローブ値(空可視性/影)から屋内外を判定するコンポーネント。 */
UCLASS(ClassGroup=(Occlusion), meta=(BlueprintSpawnableComponent))
class OCCLUSIONCHECK_API UProbeOcclusionCheckComponent : public UOcclusionCheckComponentBase
{
	GENERATED_BODY()

public:
	/** 実際に採用した指標。空を優先し、未取得時のみライトの影を使う。Noneは取得失敗。 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Occlusion")
	EProbeOcclusionMetric ResolvedMetric = EProbeOcclusionMetric::None;

	/** サンプリングするプローブデータの種類。Autoはビルド結果に応じて自動選択。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion")
	EOcclusionProbeSourceType PreferredSource = EOcclusionProbeSourceType::Auto;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual float SampleRawOcclusion() override;
	virtual FString GetDebugDetail() const override;
	virtual void DrawMethodDebug() const override;

private:
	FOcclusionProbeSampler ProbeSampler;

	/** 取得失敗の警告を1回だけ出すためのラッチ。 */
	bool bHasLoggedMissingDataWarning = false;
};
