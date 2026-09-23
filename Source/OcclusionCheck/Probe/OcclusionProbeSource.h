// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Probe/OcclusionProbeSample.h"

class UWorld;

/** Shared by every probe source and by FOcclusionProbeSampler; defined in OcclusionProbeSampler.cpp. */
DECLARE_LOG_CATEGORY_EXTERN(LogOcclusionProbe, Log, All);

/**
 * One way of reading a Lightmass-baked probe value at a world position. Implemented once per baked
 * container (FVolumetricLightmapProbeSource, FVolumeLightingSampleProbeSource) so FOcclusionProbeSampler
 * can pick between them without knowing how either is stored.
 *
 * Implementations are stateless CPU readers of data owned by the level / UMapBuildDataRegistry: they
 * never take ownership of it, and must tolerate it being absent (lighting not built, static lighting
 * disabled, or the CPU copy discarded in a cooked build).
 *
 * Game thread only.
 */
class OCCLUSIONCHECK_API IOcclusionProbeSource
{
public:
	virtual ~IOcclusionProbeSource() = default;

	/** Which baked container this source reads. Never returns Auto or None. */
	virtual EOcclusionProbeSourceType GetSourceType() const = 0;

	/**
	 * Interpolates the baked probe value at WorldLocation.
	 *
	 * On success OutSample is filled from real baked data and its bValid is set. On failure OutSample is
	 * left in an unspecified state: implementations are free to have written to it before deciding they
	 * could not produce a reading, and are not required to clear bValid. FOcclusionProbeSampler discards
	 * the sample of a failed attempt rather than relying on it, so callers should read OutSample only
	 * when this returned true.
	 *
	 * @return true if OutSample was filled from real baked data.
	 */
	virtual bool Sample(const UWorld& World, const FVector& WorldLocation, FOcclusionProbeSample& OutSample) const = 0;
};
