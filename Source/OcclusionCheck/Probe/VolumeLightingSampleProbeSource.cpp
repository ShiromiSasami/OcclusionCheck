// Copyright Epic Games, Inc. All Rights Reserved.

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

	// Tries one level's volume at WorldLocation. Returns false both when the volume doesn't cover
	// WorldLocation at all and when it covers it but InterpolateIncidentRadiancePoint() found no nearby
	// samples (AccumulatedWeight ~ 0) -- either way the caller should move on to the next level.
	bool TrySampleLevel(const FPrecomputedLightVolume* Volume, const FVector& WorldLocation, FOcclusionProbeSample& OutSample)
	{
		if (!IsVolumeUsable(Volume, WorldLocation))
		{
			return false;
		}

		float AccumulatedWeight = 0.0f;
		float AccumulatedDirectionalLightShadowing = 0.0f;
		FSHVectorRGB3 AccumulatedIncidentRadiance; // Unused, but required by the octree query below.
		FVector SkyBentNormal = FVector::ZeroVector;
		Volume->InterpolateIncidentRadiancePoint(WorldLocation, AccumulatedWeight, AccumulatedDirectionalLightShadowing, AccumulatedIncidentRadiance, SkyBentNormal);

		if (AccumulatedWeight <= KINDA_SMALL_NUMBER)
		{
			return false;
		}

		// FIndirectLightingCache::InterpolatePoint() (Runtime/Renderer/Private/IndirectLightingCache.cpp:997-1001)
		// normalizes the same accumulated outputs by dividing through by AccumulatedWeight; do the same here.
		SkyBentNormal /= AccumulatedWeight;
		AccumulatedDirectionalLightShadowing /= AccumulatedWeight;

		// FVolumeLightingSample::GetSkyBentNormalUnpacked() (Runtime/Engine/Public/PrecomputedLightVolume.h)
		// already decodes the packed normal with the shader's *2-1 convention, so this vector's length is
		// directly the fraction of the sky hemisphere visible from this point (1 = fully open).
		OutSample.SkyVisibility = FMath::Clamp<float>(static_cast<float>(SkyBentNormal.Size()), 0.0f, 1.0f);
		OutSample.bHasSkyVisibility = true;
		OutSample.DirectionalLightShadowing = FMath::Clamp(AccumulatedDirectionalLightShadowing, 0.0f, 1.0f);
		OutSample.bValid = true;
		return true;
	}
}

bool FVolumeLightingSampleProbeSource::Sample(const UWorld& World, const FVector& WorldLocation, FOcclusionProbeSample& OutSample) const
{
	if (!IsStaticLightingAllowed())
	{
		return false;
	}

	// Persistent level first, matching FVolumetricLightmapProbeSource::FindVolumetricLightmapData().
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
