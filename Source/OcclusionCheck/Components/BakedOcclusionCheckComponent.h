// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#pragma once

#include "CoreMinimal.h"
#include "Components/OcclusionCheckComponentBase.h"
#include "BakedOcclusionCheckComponent.generated.h"

DECLARE_LOG_CATEGORY_EXTERN(LogBakedOcclusion, Log, All);

/** 事前ベイクした遮蔽グリッドを定期的にサンプリングし、平滑化した遮蔽率で屋内外を判定するコンポーネント。 */
UCLASS(ClassGroup=(Occlusion), meta=(BlueprintSpawnableComponent))
class OCCLUSIONCHECK_API UBakedOcclusionCheckComponent : public UOcclusionCheckComponentBase
{
	GENERATED_BODY()

public:
	/** サンプリング対象の焼き込みグリッド。未設定・未ベイク時は全開放として扱う。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Occlusion")
	TObjectPtr<class UOcclusionBakeData> BakeDataAsset;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual float SampleRawOcclusion() override;

private:
	/** 未設定・未ベイクの警告を1回だけ出すためのラッチ。 */
	bool bHasLoggedMissingAssetWarning = false;
	bool bHasLoggedUnbakedAssetWarning = false;
};
