// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#pragma once

#include "CoreMinimal.h"
#include "Probe/OcclusionProbeSource.h"

class UWorld;
class FPrecomputedVolumetricLightmapData;

/** ボリュメトリックライトマップのブリックデータをCPU側から直接読み取る。 */
class OCCLUSIONCHECK_API FVolumetricLightmapProbeSource : public IOcclusionProbeSource
{
public:
	virtual EOcclusionProbeSourceType GetSourceType() const override { return EOcclusionProbeSourceType::VolumetricLightmap; }
	virtual bool Sample(const UWorld& World, const FVector& WorldLocation, FOcclusionProbeSample& OutSample) const override;

private:
	/** WorldLocationを覆うCPU読み取り可能なボリュメトリックライトマップデータを返す。無ければnullptr。 */
	static const FPrecomputedVolumetricLightmapData* FindVolumetricLightmapData(const UWorld& World, const FVector& WorldLocation);

	/** LevelのデータがWorldLocationを覆いCPUから読み取れるなら返す。それ以外はnullptr。 */
	static const FPrecomputedVolumetricLightmapData* GetLevelData(const UWorld& World, ULevel* Level, const FVector& WorldLocation);
};
