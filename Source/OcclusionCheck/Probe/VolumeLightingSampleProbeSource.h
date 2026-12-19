// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#pragma once

#include "CoreMinimal.h"
#include "Probe/OcclusionProbeSource.h"

class UWorld;

/** スパースボリュームライティングサンプル八分木を読み取る。クック後もCPUデータを保持する。 */
class OCCLUSIONCHECK_API FVolumeLightingSampleProbeSource : public IOcclusionProbeSource
{
public:
	virtual EOcclusionProbeSourceType GetSourceType() const override { return EOcclusionProbeSourceType::VolumeLightingSamples; }
	virtual bool Sample(const UWorld& World, const FVector& WorldLocation, FOcclusionProbeSample& OutSample) const override;
};
