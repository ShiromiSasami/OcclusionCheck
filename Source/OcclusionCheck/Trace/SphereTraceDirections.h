// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#pragma once

#include "CoreMinimal.h"

/** UTraceOcclusionCheckComponentがトレースする方向の集合を生成する。 */
struct OCCLUSIONCHECK_API FSphereTraceDirections
{
	/** フィボナッチ球面配置でNumDirections個の単位ベクトルをOutDirectionsへ均等に生成する。 */
	static void Generate(int32 NumDirections, TArray<FVector>& OutDirections);
};
