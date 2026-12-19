// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "OcclusionBakeData.generated.h"

/** 遮蔽率の3Dグリッドをトリリニア補間で読み出す、ベイク済みデータアセット。 */
UCLASS(BlueprintType)
class OCCLUSIONCHECK_API UOcclusionBakeData : public UDataAsset
{
	GENERATED_BODY()

public:
	/** グリッド原点(0,0,0)の位置。ベイク時のバウンズ最小コーナー。 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Occlusion|Bake")
	FVector GridOrigin = FVector::ZeroVector;

	/** 各軸方向のグリッドセル1つのワールド空間サイズ。 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Occlusion|Bake")
	FVector CellSize = FVector(100.0f, 100.0f, 100.0f);

	/** 各軸方向のグリッド点数（セル数ではなく点数）。 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Occlusion|Bake")
	FIntVector Dimensions = FIntVector(1, 1, 1);

	/** 開放率サンプル配列。Index = X + Y*DimX + Z*DimX*DimYで平坦化。 */
	UPROPERTY(VisibleAnywhere, Category="Occlusion|Bake")
	TArray<float> OpenFractionSamples;

	/** EndBake()でグリッド書き込みが完了するとtrueになるフラグ。 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Occlusion|Bake")
	bool bIsBaked = false;

	/** 直前に成功したベイクの完了時刻。 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Occlusion|Bake")
	FDateTime LastBakeTime;

	/** WorldLocationの開放率をトリリニア補間で返す。未ベイク時は1.0を返す。 */
	UFUNCTION(BlueprintCallable, Category="Occlusion|Bake")
	float SampleOpenFraction(const FVector& WorldLocation) const;

	/** ベイク済みかつ次元とサンプル数が整合しているかを判定する。 */
	bool IsValidGrid() const;

	/** グリッドを確保し全点を開放率1.0で初期化する。点数がint32を超えるとDimensionsを0にする。 */
	void BeginBake(const FVector& InGridOrigin, const FVector& InCellSize, const FIntVector& InDimensions);

	/** 1点分のサンプルを書き込む。GridCoordが範囲外なら何もしない。 */
	void WriteSample(const FIntVector& GridCoord, float OpenFraction);

	/** ベイクを終了しbIsBakedをtrueにする。未確保の場合は何もしない。 */
	void EndBake();

private:
	int32 GridIndex(const FIntVector& Coord) const;
};
