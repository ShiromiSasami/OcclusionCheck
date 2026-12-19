// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#pragma once

#include "CoreMinimal.h"

/** ボリュメトリックライトマップ層バッファのボクセル数を検証する純粋な算術関数群。 */
namespace VoxelLayerExtent
{
	/** DimensionsのX*Y*Zをint64で計算したボクセル数。int32だとオーバーフローする。 */
	OCCLUSIONCHECK_API int64 ComputeVoxelCount(const FIntVector& Dimensions);

	/** LayerDataNumがVoxelCount*BytesPerVoxelに正確に一致するかを返す。 */
	OCCLUSIONCHECK_API bool HasFullVoxelData(int32 LayerDataNum, const FIntVector& Dimensions, int32 BytesPerVoxel);
}
