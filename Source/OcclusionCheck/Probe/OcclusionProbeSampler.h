// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#pragma once

#include "CoreMinimal.h"
#include "Probe/OcclusionProbeSample.h"
#include "Probe/VolumeLightingSampleProbeSource.h"
#include "Probe/VolumetricLightmapProbeSource.h"

class UWorld;

/** 読み取り元のベイク済みプローブソースを選び、値を取得する。 */
class OCCLUSIONCHECK_API FOcclusionProbeSampler
{
public:
	/** Preferenceに従いソースを選び、WorldLocationのベイク済みプローブ値をOutSampleへ読み取る。 */
	bool Sample(const UWorld& World, const FVector& WorldLocation, EOcclusionProbeSourceType Preference, FOcclusionProbeSample& OutSample);

	/** 直前のSample()呼び出しで実際に読み取ったソース。何も読めなければNone。 */
	EOcclusionProbeSourceType GetResolvedSourceType() const { return ResolvedSourceType; }

private:
	FVolumetricLightmapProbeSource VolumetricLightmapSource;
	FVolumeLightingSampleProbeSource VolumeLightingSampleSource;
	EOcclusionProbeSourceType ResolvedSourceType = EOcclusionProbeSourceType::None;
};
