// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Probe/OcclusionProbeSource.h"

class UWorld;

/**
 * Reads Lightmass-baked sparse volume lighting samples: the CPU octree Lightmass fills when World
 * Settings > Lightmass > Volume Lighting Method is Sparse Volume Lighting Samples, as opposed to the
 * volumetric lightmap brick data FVolumetricLightmapProbeSource reads. Unlike the volumetric lightmap's
 * CPU copy, this octree is not editor-only data discarded at cook time: FPrecomputedLightVolume is a
 * permanent part of the level, so this source keeps working in cooked/shipping builds.
 *
 * Reads FPrecomputedLightVolume::InterpolateIncidentRadiancePoint(), a read-only octree query, from the
 * game thread even though the engine's only other caller (FIndirectLightingCache::InterpolatePoint(),
 * Runtime/Renderer/Private/IndirectLightingCache.cpp) runs it on the render thread; nothing about the
 * query touches render thread state, and IsAddedToScene() below excludes levels mid-swap of their data.
 */
class OCCLUSIONCHECK_API FVolumeLightingSampleProbeSource : public IOcclusionProbeSource
{
public:
	virtual EOcclusionProbeSourceType GetSourceType() const override { return EOcclusionProbeSourceType::VolumeLightingSamples; }
	virtual bool Sample(const UWorld& World, const FVector& WorldLocation, FOcclusionProbeSample& OutSample) const override;
};
