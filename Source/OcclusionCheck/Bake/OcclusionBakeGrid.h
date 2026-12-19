// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#pragma once

#include "CoreMinimal.h"

/** グリッドの次元・セルサイズ・総点数を求める純粋関数群。 */
namespace OcclusionBakeGrid
{
	/** 半径と目標間隔から、各軸のサンプル点数を求める。間隔が0以下なら1.0uu扱い。 */
	OCCLUSIONCHECK_API FIntVector ComputeDimensions(const FVector& Extent, float Spacing);

	/** 点数から実際のセル間隔を求める。点が1つの軸はMax(Spacing, 1.0)を使う。 */
	OCCLUSIONCHECK_API FVector ComputeCellSize(const FIntVector& Dimensions, const FVector& Extent, float Spacing);

	/** 各軸の点数を掛け合わせた総点数を、MAX_int32で飽和させて返す。 */
	OCCLUSIONCHECK_API int32 SaturatingPointCount(const FIntVector& Dimensions);
}

/** ボリューム範囲と目標間隔から決まるサンプル格子の配置。 */
struct OCCLUSIONCHECK_API FOcclusionBakeGridLayout
{
	FVector Origin = FVector::ZeroVector;
	FVector CellSize = FVector::OneVector;
	FIntVector Dimensions = FIntVector(1, 1, 1);

	/** 範囲の中心と半径、目標間隔から配置を求める。 */
	static FOcclusionBakeGridLayout FromBounds(const FVector& Center, const FVector& Extent, float Spacing);

	/** 総サンプル点数。MAX_int32で飽和する。 */
	int32 PointCount() const;

	/** 格子座標に対応する世界座標。 */
	FVector PointLocation(const FIntVector& Coordinate) const;

	/** 全格子点をZ→Y→Xの順に1度ずつ走査する。 */
	void ForEachPoint(TFunctionRef<void(const FIntVector& Coordinate, const FVector& Location)> Visitor) const;
};
