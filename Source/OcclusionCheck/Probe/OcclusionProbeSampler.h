// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Probe/OcclusionProbeSample.h"
#include "Probe/VolumeLightingSampleProbeSource.h"
#include "Probe/VolumetricLightmapProbeSource.h"

class UWorld;

/**
 * Picks which baked probe source to read from and reads it. Owns one instance of every
 * IOcclusionProbeSource implementation (both stateless) and resolves Auto to whichever one has data,
 * preferring the volumetric lightmap. Does not interpret or smooth the sampled values; that's left to
 * the caller.
 */
class OCCLUSIONCHECK_API FOcclusionProbeSampler
{
public:
	/**
	 * Selects a source per Preference and reads the baked probe value at WorldLocation.
	 * @return true if OutSample was filled from real baked data.
	 */
	bool Sample(const UWorld& World, const FVector& WorldLocation, EOcclusionProbeSourceType Preference, FOcclusionProbeSample& OutSample);

	/** The source actually read by the most recent Sample() call. None if it couldn't read anything. */
	EOcclusionProbeSourceType GetResolvedSourceType() const { return ResolvedSourceType; }

private:
	FVolumetricLightmapProbeSource VolumetricLightmapSource;
	FVolumeLightingSampleProbeSource VolumeLightingSampleSource;
	EOcclusionProbeSourceType ResolvedSourceType = EOcclusionProbeSourceType::None;
};
