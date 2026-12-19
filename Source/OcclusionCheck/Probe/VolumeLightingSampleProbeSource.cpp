// Copyright (c) 2026 ShiromiSasami. Licensed under the MIT License.

#include "Probe/VolumeLightingSampleProbeSource.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "PrecomputedLightVolume.h"
#include "RenderUtils.h"

namespace
{
	bool IsVolumeUsable(const FPrecomputedLightVolume* Volume, const FVector& WorldLocation)
	{
		return Volume != nullptr
			&& Volume->IsAddedToScene()
			&& Volume->IntersectBounds(FBoxSphereBounds(WorldLocation, FVector::ZeroVector, 0.0f));
	}

	/** 1レベルのボリュームからWorldLocationの値を読み取る。カバー外か近傍サンプルが無ければ失敗。 */
	bool TrySampleLevel(const FPrecomputedLightVolume* Volume, const FVector& WorldLocation, FOcclusionProbeSample& OutSample)
	{
		if (!IsVolumeUsable(Volume, WorldLocation))
		{
			return false;
		}

		float AccumulatedWeight = 0.0f;
		float AccumulatedDirectionalLightShadowing = 0.0f;
		FSHVectorRGB3 AccumulatedIncidentRadiance;
		FVector SkyBentNormal = FVector::ZeroVector;
		Volume->InterpolateIncidentRadiancePoint(WorldLocation, AccumulatedWeight, AccumulatedDirectionalLightShadowing, AccumulatedIncidentRadiance, SkyBentNormal);

		if (AccumulatedWeight <= KINDA_SMALL_NUMBER)
		{
			return false;
		}

		SkyBentNormal /= AccumulatedWeight;
		AccumulatedDirectionalLightShadowing /= AccumulatedWeight;

		// Sky Bent Normalは高品質ライトマップデータでのみ有効。
		OutSample.bSkyVisibilityAvailable = Volume->IsUsingHighQualityLightMap();
		if (OutSample.bSkyVisibilityAvailable)
		{
			OutSample.SkyVisibility = FMath::Clamp<float>(static_cast<float>(SkyBentNormal.Size()), 0.0f, 1.0f);
		}
		OutSample.DirectionalLightShadowing = FMath::Clamp(AccumulatedDirectionalLightShadowing, 0.0f, 1.0f);
		OutSample.bDirectionalShadowingAvailable = true;
		return true;
	}
}

bool FVolumeLightingSampleProbeSource::Sample(const UWorld& World, const FVector& WorldLocation, FOcclusionProbeSample& OutSample) const
{
	OutSample = FOcclusionProbeSample{};
	if (!IsStaticLightingAllowed())
	{
		return false;
	}

	if (World.PersistentLevel != nullptr && TrySampleLevel(World.PersistentLevel->PrecomputedLightVolume, WorldLocation, OutSample))
	{
		return true;
	}

	for (ULevel* Level : World.GetLevels())
	{
		if (Level == nullptr || Level == World.PersistentLevel)
		{
			continue;
		}

		if (TrySampleLevel(Level->PrecomputedLightVolume, WorldLocation, OutSample))
		{
			return true;
		}
	}

	return false;
}
